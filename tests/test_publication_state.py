import json
import os
import tempfile
import unittest
from unittest import mock

from scripts import publication_state as ps

CENTRAL = "org/central"
REPO = "org/repo"
SHA = "a" * 40
TREE = "b" * 40
TAG_SHA = "c" * 40
VERSION = "1.2.3"


def manifest(with_pypi=True, with_registry=True):
    port = {
        "directory": "Demo",
        "repository": REPO,
        "version": VERSION,
        "tag_prefix": "ports/Demo/v",
    }
    if with_pypi:
        port["pypi"] = "demo-pkg"
    if with_registry:
        port["registry"] = {"namespace": "org", "component": "demo"}
    return {"project": "Demo", "default_branch": "main", "ports": {"demo": port}}


def source_message(central=CENTRAL):
    return f"Release {VERSION}\n\nSource: https://github.com/{central}/commit/{SHA}"


class FakeGitHub:
    def __init__(self):
        self.branch = 200
        self.tag = 200
        self.release = 200
        self.pypi = 200
        self.registry = 200
        self.tag_tree = TREE
        self.tag_message = source_message()
        self.changelog = f"# Changelog\n\n## [{VERSION}] - 2026-01-01\n\n- item\n"
        self.changelog_status = 200
        self.registry_versions = [{"version": VERSION}]
        self.tag_type = "commit"
        self.remote_tag_message = None
        self.urls = []
        self.headers = {}

    def get(self, url, headers=None):
        self.urls.append(url)
        self.headers[url] = dict(headers or {})
        repo = f"https://api.github.com/repos/{REPO}"
        if url == f"{repo}/git/ref/heads/main":
            return self.branch, json.dumps({"object": {"sha": SHA, "type": "commit"}}) if self.branch == 200 else ""
        if url == f"{repo}/git/commits/{SHA}":
            return 200, json.dumps({"tree": {"sha": TREE}, "message": "branch"})
        if url == f"{repo}/contents/CHANGELOG.md?ref=main":
            if self.changelog_status != 200:
                return self.changelog_status, ""
            return 200, self.changelog
        if url == f"{repo}/git/ref/tags/v{VERSION}":
            if self.tag != 200:
                return self.tag, ""
            body = {"object": {"sha": TAG_SHA, "type": self.tag_type}}
            return 200, json.dumps(body)
        if url == f"{repo}/git/tags/{TAG_SHA}":
            if self.tag_type != "tag":
                return 404, ""
            return 200, json.dumps({"object": {"sha": TAG_SHA, "type": "commit"}})
        if url == f"{repo}/git/commits/{TAG_SHA}":
            return 200, json.dumps(
                {"tree": {"sha": self.tag_tree}, "message": self.tag_message}
            )
        if url == "https://api.github.com/repos/org/repo/releases/tags/v" + VERSION:
            return (self.release, "{}" if self.release == 200 else "")
        if url == f"https://pypi.org/pypi/demo-pkg/{VERSION}/json":
            return (self.pypi, "{}" if self.pypi == 200 else "")
        if url == "https://components.espressif.com/api/components/org/demo":
            if self.registry != 200:
                return self.registry, ""
            return 200, json.dumps({"versions": self.registry_versions})
        return 404, ""


class PublicationStateTests(unittest.TestCase):
    def complete(self):
        fake = FakeGitHub()
        pub = ps.check_publication(manifest(), "demo", VERSION, fake.get, CENTRAL)
        return fake, pub

    def test_complete_all_channels(self):
        _, pub = self.complete()
        self.assertTrue(pub.complete)
        self.assertEqual(
            set(pub.stages),
            {"branch", "tag", "release", "pypi", "registry"},
        )
        self.assertTrue(all(stage is ps.Stage.COMPLETE for stage in pub.stages.values()))
        self.assertEqual(ps.dispatch_plan({"demo": pub}), [])

    def test_tag_exists_release_missing_is_incomplete_and_plans_release_only(self):
        fake = FakeGitHub()
        fake.release = 404
        pub = ps.check_publication(manifest(), "demo", VERSION, fake.get, CENTRAL)
        self.assertFalse(pub.complete)
        self.assertIs(pub.stages["release"], ps.Stage.PENDING)
        plan = ps.dispatch_plan({"demo": pub})
        self.assertEqual(plan, [{"port": "demo", "version": VERSION, "missing": ["release"]}])

    def test_release_complete_pypi_missing_plans_pypi_only(self):
        fake = FakeGitHub()
        fake.pypi = 404
        pub = ps.check_publication(manifest(), "demo", VERSION, fake.get, CENTRAL)
        self.assertFalse(pub.complete)
        plan = ps.dispatch_plan({"demo": pub})
        self.assertEqual(plan[0]["missing"], ["pypi"])

    def test_release_complete_registry_version_missing_plans_registry_only(self):
        fake = FakeGitHub()
        fake.registry_versions = [{"version": "0.0.1"}]
        pub = ps.check_publication(manifest(), "demo", VERSION, fake.get, CENTRAL)
        self.assertFalse(pub.complete)
        plan = ps.dispatch_plan({"demo": pub})
        self.assertEqual(plan[0]["missing"], ["registry"])

    def test_create_release_422_verifies_release(self):
        calls = []

        def opener(method, url, headers, body=None):
            calls.append((method, url))
            if method == "POST":
                return 422, '{"message":"already_exists"}'
            return 200, "{}"

        self.assertIs(
            ps.ensure_release(REPO, f"v{VERSION}", "body", "token", opener),
            ps.Stage.COMPLETE,
        )
        self.assertEqual([c[0] for c in calls], ["POST", "GET"])

        def missing(method, url, headers, body=None):
            return (422, '{"message":"already_exists"}') if method == "POST" else (404, "{}")

        with self.assertRaises(ps.PublicationError) as caught:
            ps.ensure_release(REPO, f"v{VERSION}", "body", "token", missing)
        self.assertIn("already_exists", str(caught.exception))

    def test_create_release_201_and_other_error(self):
        self.assertIs(
            ps.ensure_release(REPO, "v1", "b", "t", lambda *a: (201, "{}")),
            ps.Stage.COMPLETE,
        )
        with self.assertRaises(ps.PublicationError):
            ps.ensure_release(REPO, "v1", "b", "t", lambda *a: (500, "failed"))

    def test_existing_tag_with_different_tree_is_invalid(self):
        fake = FakeGitHub()
        fake.tag_tree = "d" * 40
        pub = ps.check_publication(manifest(), "demo", VERSION, fake.get, CENTRAL)
        self.assertIs(pub.stages["tag"], ps.Stage.INVALID)
        self.assertFalse(pub.complete)
        with self.assertRaises(ps.PublicationError):
            ps.dispatch_plan({"demo": pub})

    def test_tag_without_source_trailer_or_wrong_repo_is_invalid(self):
        for message in (
            f"Release {VERSION}",
            f"Release {VERSION}\n\nSource: https://github.com/other/repo/commit/{SHA}",
        ):
            fake = FakeGitHub()
            fake.tag_message = message
            pub = ps.check_publication(manifest(), "demo", VERSION, fake.get, CENTRAL)
            self.assertIs(pub.stages["tag"], ps.Stage.INVALID, message)

    def test_branch_newer_changelog_is_invalid(self):
        fake = FakeGitHub()
        fake.changelog = "# Changelog\n\n## [9.9.9]\n"
        pub = ps.check_publication(manifest(), "demo", VERSION, fake.get, CENTRAL)
        self.assertIs(pub.stages["branch"], ps.Stage.INVALID)
        self.assertIs(pub.stages["tag"], ps.Stage.INVALID)
        self.assertFalse(pub.complete)

    def test_branch_changelog_accepts_v_prefix(self):
        fake = FakeGitHub()
        fake.changelog = f"# Changelog\n\n## v{VERSION} - 2026-01-01\n\n- item\n"
        pub = ps.check_publication(manifest(), "demo", VERSION, fake.get, CENTRAL)
        self.assertTrue(pub.complete)

    def test_changelog_uses_authenticated_contents_api(self):
        fake = FakeGitHub()
        with mock.patch.dict(os.environ, {"GH_TOKEN": "test-token"}):
            pub = ps.check_publication(manifest(), "demo", VERSION, fake.get, CENTRAL)
        self.assertTrue(pub.complete)
        url = f"https://api.github.com/repos/{REPO}/contents/CHANGELOG.md?ref=main"
        self.assertIn(url, fake.urls)
        self.assertEqual(fake.headers[url]["Accept"], "application/vnd.github.raw+json")
        self.assertEqual(fake.headers[url]["Authorization"], "Bearer test-token")
        self.assertFalse(any("raw.githubusercontent.com" in item for item in fake.urls))

    def test_transient_http_status_is_retried(self):
        fake = FakeGitHub()
        original = fake.get
        failures = []

        def flaky(url, headers=None):
            if url.endswith("/git/ref/heads/main") and len(failures) < 2:
                failures.append(url)
                return 429, "rate limited"
            return original(url, headers)

        with mock.patch.object(ps.time, "sleep") as sleep:
            pub = ps.check_publication(manifest(), "demo", VERSION, flaky, CENTRAL)
        self.assertTrue(pub.complete)
        self.assertEqual(len(failures), 2)
        self.assertEqual([call.args[0] for call in sleep.call_args_list], [1.0, 2.0])

    def test_persistent_transient_status_is_error_not_invalid(self):
        fake = FakeGitHub()
        original = fake.get
        calls = []

        def unavailable(url, headers=None):
            if "/contents/CHANGELOG.md" in url:
                calls.append(url)
                return 503, "unavailable"
            return original(url, headers)

        with mock.patch.object(ps.time, "sleep"), self.assertRaises(ps.PublicationError) as caught:
            ps.check_publication(manifest(), "demo", VERSION, unavailable, CENTRAL)
        self.assertEqual(len(calls), ps.RETRY_ATTEMPTS)
        self.assertIn("HTTP 503", str(caught.exception))
        self.assertIn("CHANGELOG.md", str(caught.exception))

    def test_network_error_is_retried_then_raised(self):
        calls = []

        def broken(url, headers=None):
            calls.append(url)
            raise ps.PublicationError(f"GET {url} failed: timed out")

        with mock.patch.object(ps.time, "sleep"), self.assertRaises(ps.PublicationError) as caught:
            ps.check_publication(manifest(), "demo", VERSION, broken, CENTRAL)
        self.assertEqual(len(calls), ps.RETRY_ATTEMPTS)
        self.assertIn("timed out", str(caught.exception))

    def test_invalid_state_error_includes_stage_details(self):
        fake = FakeGitHub()
        fake.tag_tree = "d" * 40
        pub = ps.check_publication(manifest(), "demo", VERSION, fake.get, CENTRAL)
        with self.assertRaises(ps.PublicationError) as caught:
            ps.dispatch_plan({"demo": pub})
        self.assertIn("tag=INVALID (tag tree differs from branch head tree)", str(caught.exception))

    def test_branch_behind_target_is_pending_for_new_version(self):
        fake = FakeGitHub()
        fake.changelog = "# Changelog\n\n## [1.2.2] - 2026-01-01\n"
        fake.tag = 404
        fake.release = 404
        fake.pypi = 404
        fake.registry = 404
        pub = ps.check_publication(manifest(), "demo", VERSION, fake.get, CENTRAL)
        self.assertIs(pub.stages["branch"], ps.Stage.PENDING)
        self.assertIs(pub.stages["tag"], ps.Stage.PENDING)
        plan = ps.dispatch_plan({"demo": pub})
        self.assertEqual(
            plan,
            [{"port": "demo", "version": VERSION,
              "missing": ["branch", "tag", "release", "pypi", "registry"]}],
        )

    def test_configured_stages_omit_absent_channels(self):
        self.assertEqual(
            ps.configured_stages(manifest(with_pypi=False, with_registry=False)["ports"]["demo"]),
            ("branch", "tag", "release"),
        )
        self.assertEqual(
            ps.configured_stages(manifest(with_pypi=True, with_registry=False)["ports"]["demo"]),
            ("branch", "tag", "release", "pypi"),
        )

    def test_annotated_tag_is_resolved(self):
        fake = FakeGitHub()
        fake.tag_type = "tag"
        pub = ps.check_publication(manifest(), "demo", VERSION, fake.get, CENTRAL)
        self.assertTrue(pub.complete)

    def test_failure_injection_plan_retries_only_missing_stages(self):
        complete_fake = FakeGitHub()
        complete_pub = ps.check_publication(
            manifest(), "demo", VERSION, complete_fake.get, CENTRAL
        )
        for missing, expected in (
            ("release", ["release"]),
            ("pypi", ["pypi"]),
            ("registry", ["registry"]),
        ):
            fake = FakeGitHub()
            setattr(fake, missing, 404)
            pub = ps.check_publication(manifest(), "demo", VERSION, fake.get, CENTRAL)
            self.assertFalse(pub.complete)
            plan = ps.dispatch_plan({"demo": pub})
            self.assertEqual(plan, [{"port": "demo", "version": VERSION, "missing": expected}])
            self.assertTrue(complete_pub.complete)
            self.assertEqual(ps.dispatch_plan({"complete": complete_pub}), [])

    def test_cli_dry_run_and_incomplete_exit_codes(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = os.path.join(tmp, "ports.json")
            with open(path, "w", encoding="utf-8") as handle:
                json.dump(manifest(), handle)
            self.assertEqual(
                ps.main(["--manifest", path, "--dry-run", "--json"]),
                0,
            )
            fake = FakeGitHub()
            fake.release = 404
            with mock.patch.dict(os.environ, {"GITHUB_REPOSITORY": CENTRAL}), mock.patch.object(
                ps, "_default_http_get", fake.get
            ):
                self.assertEqual(ps.main(["--manifest", path]), 2)
                self.assertEqual(ps.main(["--manifest", path, "--plan"]), 2)
            fake.release = 200

            def broken(url, headers=None):
                raise ps.PublicationError("network down")

            with mock.patch.object(ps.time, "sleep"), mock.patch.object(
                ps, "_default_http_get", broken
            ):
                self.assertEqual(ps.main(["--manifest", path]), 1)
            with mock.patch.dict(os.environ, {"GITHUB_REPOSITORY": CENTRAL}), mock.patch.object(
                ps, "_default_http_get", fake.get
            ):
                self.assertEqual(ps.main(["--manifest", path, "--port", "demo", "--json"]), 0)


if __name__ == "__main__":
    unittest.main()
