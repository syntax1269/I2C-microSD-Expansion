#!/usr/bin/env python3
"""Per-channel publication state reconciliation for the port libraries.

Reads the manifest, checks each configured publication channel, and prints the
missing stages. All network access is bounded and injectable for tests.
"""

from __future__ import annotations

import argparse
import json
import os
import re
import sys
import time
import urllib.error
import urllib.request
from dataclasses import dataclass
from enum import Enum
from typing import Callable


class PublicationError(RuntimeError):
    """Raised when a channel cannot be checked or a release cannot be verified."""


class Stage(Enum):
    COMPLETE = "COMPLETE"
    PENDING = "PENDING"
    INVALID = "INVALID"
    NOT_CONFIGURED = "NOT_CONFIGURED"


@dataclass(frozen=True)
class PortPublication:
    port: str
    version: str
    stages: dict[str, Stage]
    details: dict[str, str]

    @property
    def complete(self) -> bool:
        return all(stage is Stage.COMPLETE for stage in self.stages.values())


HttpGet = Callable[..., tuple[int, str]]
Opener = Callable[..., tuple[int, str]]

GITHUB_API = "https://api.github.com"
DEFAULT_CENTRAL_REPO = "syntax1269/I2C-microSD-Expansion"
TRANSIENT_STATUSES = frozenset({403, 429, 500, 502, 503, 504})
RETRY_ATTEMPTS = 3
RETRY_DELAY_SECONDS = 1.0


def configured_stages(port: dict) -> tuple[str, ...]:
    stages = ["branch", "tag", "release"]
    if port.get("pypi"):
        stages.append("pypi")
    if port.get("registry"):
        stages.append("registry")
    return tuple(stages)


def _github_headers(token: str | None = None) -> dict[str, str]:
    headers = {"Accept": "application/vnd.github+json"}
    if token:
        headers["Authorization"] = f"Bearer {token}"
    return headers


def _default_http_get(url: str, headers: dict[str, str] | None = None) -> tuple[int, str]:
    request = urllib.request.Request(url, headers=headers or {})
    try:
        with urllib.request.urlopen(request, timeout=15) as response:
            return response.status, response.read().decode("utf-8", "replace")
    except urllib.error.HTTPError as exc:
        body = exc.read().decode("utf-8", "replace") if exc.fp else ""
        return exc.code, body
    except Exception as exc:  # noqa: BLE001 - wrapped as PublicationError by callers
        raise PublicationError(f"GET {url} failed: {exc}") from exc


def _default_opener(
    method: str,
    url: str,
    headers: dict[str, str],
    body: bytes | None = None,
) -> tuple[int, str]:
    request = urllib.request.Request(url, data=body, headers=headers, method=method)
    try:
        with urllib.request.urlopen(request, timeout=15) as response:
            return response.status, response.read().decode("utf-8", "replace")
    except urllib.error.HTTPError as exc:
        text = exc.read().decode("utf-8", "replace") if exc.fp else ""
        return exc.code, text
    except Exception as exc:  # noqa: BLE001
        raise PublicationError(f"{method} {url} failed: {exc}") from exc


def _json_body(text: str) -> dict:
    try:
        value = json.loads(text)
    except (TypeError, ValueError) as exc:
        raise PublicationError("response was not valid JSON") from exc
    if not isinstance(value, dict):
        raise PublicationError("response JSON was not an object")
    return value


def _get_json(url: str, headers: dict[str, str], http_get: HttpGet) -> tuple[int, dict | None]:
    status, text = http_get(url, headers=headers)
    if status != 200:
        return status, None
    return status, _json_body(text)


def _with_retry(http_get: HttpGet) -> HttpGet:
    """Retry transient failures; raise PublicationError when they persist."""

    def get(url: str, headers: dict[str, str] | None = None) -> tuple[int, str]:
        last_status = 0
        for attempt in range(1, RETRY_ATTEMPTS + 1):
            try:
                status, text = http_get(url, headers=headers)
            except PublicationError:
                if attempt == RETRY_ATTEMPTS:
                    raise
            else:
                if status not in TRANSIENT_STATUSES:
                    return status, text
                last_status = status
            if attempt < RETRY_ATTEMPTS:
                time.sleep(RETRY_DELAY_SECONDS * attempt)
        raise PublicationError(
            f"GET {url} returned HTTP {last_status} after {RETRY_ATTEMPTS} attempts"
        )

    return get


def _top_changelog_version(text: str) -> str | None:
    for line in text.splitlines():
        match = re.match(r"^##\s+\[?[vV]?([^\]\s(]+)\]?", line.strip())
        if match:
            return match.group(1)
    return None


def _false_stage_error(status: int) -> Stage:
    return Stage.PENDING if status == 404 else Stage.INVALID


def _parse_version(value: str | None) -> tuple[int, ...] | None:
    if not value:
        return None
    cleaned = value.strip().lstrip("vV")
    parts = cleaned.split(".")
    if not parts or not all(part.isdigit() for part in parts):
        return None
    return tuple(int(part) for part in parts)


def check_publication(
    manifest: dict,
    port_key: str,
    version: str,
    http_get: HttpGet = _default_http_get,
    central_repo: str = DEFAULT_CENTRAL_REPO,
) -> PortPublication:
    ports = manifest.get("ports", {})
    if port_key not in ports:
        raise PublicationError(f"unknown port: {port_key}")
    port = ports[port_key]
    repository = port.get("repository")
    if not repository:
        raise PublicationError(f"port {port_key} has no repository")
    branch = manifest.get("default_branch") or port.get("default_branch") or "main"
    configured = configured_stages(port)
    stages: dict[str, Stage] = {}
    details: dict[str, str] = {}
    token = os.environ.get("GH_TOKEN")
    api_headers = _github_headers(token)
    repo_url = f"{GITHUB_API}/repos/{repository}"
    http_get = _with_retry(http_get)

    branch_tree: str | None = None
    status, ref = _get_json(f"{repo_url}/git/ref/heads/{branch}", api_headers, http_get)
    if status != 200 or ref is None:
        stages["branch"] = _false_stage_error(status)
        details["branch"] = f"branch {branch} lookup returned {status}"
    else:
        branch_sha = (ref.get("object") or {}).get("sha", "")
        c_status, commit = _get_json(f"{repo_url}/git/commits/{branch_sha}", api_headers, http_get)
        if c_status != 200 or commit is None:
            stages["branch"] = Stage.INVALID
            details["branch"] = f"branch commit lookup returned {c_status}"
        else:
            branch_tree = (commit.get("tree") or {}).get("sha", "") or None
            changelog_url = f"{repo_url}/contents/CHANGELOG.md?ref={branch}"
            changelog_headers = dict(api_headers)
            changelog_headers["Accept"] = "application/vnd.github.raw+json"
            c_status, changelog_text = http_get(changelog_url, headers=changelog_headers)
            top = _top_changelog_version(changelog_text) if c_status == 200 else None
            if c_status != 200:
                stages["branch"] = Stage.INVALID if c_status != 404 else Stage.PENDING
                details["branch"] = f"CHANGELOG.md lookup returned {c_status}"
            elif top != version:
                top_version = _parse_version(top)
                target_version = _parse_version(version)
                if top_version is not None and target_version is not None and top_version < target_version:
                    stages["branch"] = Stage.PENDING
                    details["branch"] = (
                        f"CHANGELOG.md top heading is {top!r}; branch is behind {version!r}"
                    )
                else:
                    stages["branch"] = Stage.INVALID
                    details["branch"] = f"CHANGELOG.md top heading is {top!r}, expected {version!r}"
            else:
                stages["branch"] = Stage.COMPLETE
                details["branch"] = f"{branch} at {branch_sha}"

    tag = f"v{version}"
    tag_stage = Stage.PENDING
    tag_detail = f"tag {tag} not found"
    status, tag_ref = _get_json(f"{repo_url}/git/ref/tags/{tag}", api_headers, http_get)
    if status == 200 and tag_ref is not None:
        obj = tag_ref.get("object") or {}
        obj_sha = obj.get("sha", "")
        obj_type = obj.get("type", "commit")
        commit_obj: dict | None = None
        if obj_type == "tag":
            t_status, tag_obj = _get_json(f"{repo_url}/git/tags/{obj_sha}", api_headers, http_get)
            if t_status == 200 and tag_obj is not None:
                target = tag_obj.get("object") or {}
                obj_sha = target.get("sha", "")
            else:
                tag_detail = f"annotated tag lookup returned {t_status}"
                stages["tag"] = Stage.INVALID
                tag_stage = Stage.INVALID
        if stages.get("tag") is None:
            c_status, commit_obj = _get_json(f"{repo_url}/git/commits/{obj_sha}", api_headers, http_get)
            if c_status != 200 or commit_obj is None:
                tag_detail = f"tag commit lookup returned {c_status}"
                tag_stage = Stage.INVALID
            else:
                tag_tree = (commit_obj.get("tree") or {}).get("sha", "") or None
                message = ((commit_obj.get("commit") or commit_obj).get("message") or "")
                expected_source = f"Source: https://github.com/{central_repo}/commit/"
                source_match = re.search(
                    re.escape(expected_source) + r"([0-9a-f]{40})\b", message
                )
                if source_match is None:
                    tag_detail = "tag commit lacks the expected Source trailer"
                    tag_stage = Stage.INVALID
                elif branch_tree is not None and tag_tree != branch_tree:
                    tag_detail = "tag tree differs from branch head tree"
                    tag_stage = Stage.INVALID
                elif branch_tree is None:
                    tag_detail = "branch head tree unavailable"
                    tag_stage = Stage.PENDING
                else:
                    tag_detail = f"{tag} resolves to {obj_sha}"
                    tag_stage = Stage.COMPLETE
    elif status != 404:
        tag_detail = f"tag lookup returned {status}"
        tag_stage = Stage.INVALID
    if stages.get("branch") is not Stage.COMPLETE and tag_stage is Stage.COMPLETE:
        tag_stage = Stage.INVALID
        tag_detail = "branch validation failed"
    stages["tag"] = tag_stage
    details["tag"] = tag_detail

    release_stage = Stage.PENDING
    release_detail = f"release {tag} not found"
    status, release = _get_json(f"{repo_url}/releases/tags/{tag}", api_headers, http_get)
    if status == 200 and release is not None:
        release_stage = Stage.COMPLETE
        release_detail = f"release {tag} exists"
    elif status != 404:
        release_stage = Stage.INVALID
        release_detail = f"release lookup returned {status}"
    stages["release"] = release_stage
    details["release"] = release_detail

    if port.get("pypi"):
        package = port["pypi"]
        status, _ = http_get(f"https://pypi.org/pypi/{package}/{version}/json")
        if status == 200:
            stages["pypi"] = Stage.COMPLETE
            details["pypi"] = f"{package} {version} exists"
        elif status == 404:
            stages["pypi"] = Stage.PENDING
            details["pypi"] = f"{package} {version} not found"
        else:
            stages["pypi"] = Stage.INVALID
            details["pypi"] = f"PyPI lookup returned {status}"

    if port.get("registry"):
        registry = port["registry"]
        namespace = registry.get("namespace", "")
        component = registry.get("component", "")
        url = f"https://components.espressif.com/api/components/{namespace}/{component}"
        status, data = _get_json(url, {}, http_get)
        if status == 200 and data is not None:
            versions = [
                str(entry.get("version"))
                for entry in data.get("versions", [])
                if isinstance(entry, dict)
            ]
            if version in versions:
                stages["registry"] = Stage.COMPLETE
                details["registry"] = f"{namespace}/{component} {version} exists"
            else:
                stages["registry"] = Stage.PENDING
                details["registry"] = f"{namespace}/{component} {version} not found"
        elif status == 404:
            stages["registry"] = Stage.PENDING
            details["registry"] = f"{namespace}/{component} not found"
        else:
            stages["registry"] = Stage.INVALID
            details["registry"] = f"registry lookup returned {status}"

    # Keep only configured channels in the public stage mapping.
    stages = {name: stages[name] for name in configured}
    details = {name: details.get(name, "") for name in configured}
    return PortPublication(port_key, version, stages, details)


def ensure_release(
    repository: str,
    tag: str,
    body: str,
    token: str,
    opener: Opener = _default_opener,
) -> Stage:
    headers = _github_headers(token)
    headers["Content-Type"] = "application/json"
    payload = json.dumps({"tag_name": tag, "name": tag, "body": body}).encode("utf-8")
    post_url = f"{GITHUB_API}/repos/{repository}/releases"
    status, post_body = opener("POST", post_url, headers, payload)
    if status == 201:
        return Stage.COMPLETE
    if status == 422:
        get_url = f"{GITHUB_API}/repos/{repository}/releases/tags/{tag}"
        get_status, _ = opener("GET", get_url, _github_headers(token), None)
        if get_status == 200:
            return Stage.COMPLETE
        raise PublicationError(
            f"release create returned 422 and verification returned {get_status}: {post_body}"
        )
    raise PublicationError(f"release create returned {status}: {post_body}")


def dispatch_plan(checks: dict[str, PortPublication]) -> list[dict[str, object]]:
    invalid: list[str] = []
    for key, pub in checks.items():
        if not any(status is Stage.INVALID for status in pub.stages.values()):
            continue
        stages: list[str] = []
        for stage, status in pub.stages.items():
            if status is not Stage.INVALID:
                continue
            detail = pub.details.get(stage, "")
            text = f"{stage}={status.value}"
            stages.append(f"{text} ({detail})" if detail else text)
        invalid.append(f"{key} {pub.version}: " + ", ".join(stages))
    if invalid:
        raise PublicationError("invalid publication state: " + "; ".join(invalid))
    plan: list[dict[str, object]] = []
    for key, pub in checks.items():
        missing = [
            stage for stage, status in pub.stages.items()
            if status is Stage.PENDING
        ]
        if missing:
            plan.append({"port": key, "version": pub.version, "missing": missing})
    return plan


def _load_manifest(path: str) -> dict:
    try:
        with open(path, "r", encoding="utf-8") as handle:
            return json.load(handle)
    except OSError as exc:
        raise PublicationError(f"cannot read manifest {path}: {exc}") from exc
    except ValueError as exc:
        raise PublicationError(f"invalid manifest JSON in {path}: {exc}") from exc


def _print_table(checks: dict[str, PortPublication], plan: list[dict[str, object]]) -> None:
    print("| Port | Version | " + " | ".join(
        ("Branch", "Tag", "Release", "PyPI", "Registry")
    ) + " |")
    print("|---|---|---|---|---|---|---|")
    for key, pub in checks.items():
        cells = [
            pub.stages.get(name, Stage.NOT_CONFIGURED).value
            for name in ("branch", "tag", "release", "pypi", "registry")
        ]
        print(f"| {key} | {pub.version} | " + " | ".join(cells) + " |")
    if plan:
        print("\nPending stages:")
        for item in plan:
            print(f"- {item['port']} {item['version']}: {', '.join(item['missing'])}")
    else:
        print("\nAll configured stages are complete.")


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--manifest", default="ports.json")
    parser.add_argument("--port")
    parser.add_argument("--version")
    parser.add_argument("--json", action="store_true")
    parser.add_argument("--plan", action="store_true")
    parser.add_argument("--dry-run", action="store_true")
    args = parser.parse_args(argv)

    try:
        manifest = _load_manifest(args.manifest)
        ports = manifest.get("ports", {})
        selected = [args.port] if args.port else list(ports)
        for key in selected:
            if key not in ports:
                raise PublicationError(f"unknown port: {key}")
        central_repo = os.environ.get("GITHUB_REPOSITORY") or DEFAULT_CENTRAL_REPO
        checks: dict[str, PortPublication] = {}
        for key in selected:
            version = args.version or ports[key].get("version", "")
            if not version:
                raise PublicationError(f"port {key} has no version")
            if args.dry_run:
                stages = {name: Stage.PENDING for name in configured_stages(ports[key])}
                details = {name: "dry-run" for name in stages}
                checks[key] = PortPublication(key, version, stages, details)
            else:
                checks[key] = check_publication(
                    manifest, key, version, _default_http_get, central_repo
                )
        plan = dispatch_plan(checks)
    except PublicationError as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 1

    if args.plan:
        print(json.dumps(plan, indent=2))
    elif args.json:
        document = {
            "dry_run": args.dry_run,
            "ports": [
                {
                    "port": pub.port,
                    "version": pub.version,
                    "complete": pub.complete,
                    "stages": {name: stage.value for name, stage in pub.stages.items()},
                    "details": pub.details,
                }
                for pub in checks.values()
            ],
            "plan": plan,
        }
        print(json.dumps(document, indent=2))
    else:
        _print_table(checks, plan)

    if args.dry_run:
        return 0
    return 2 if plan else 0


if __name__ == "__main__":
    sys.exit(main())
