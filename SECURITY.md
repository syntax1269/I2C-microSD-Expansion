# Security Policy

## 1. Supported versions

The latest released version of each library listed in
[`ports.json`](ports.json) is supported with security fixes. Older minor and
patch releases are unsupported unless a published security advisory says
otherwise. Check `ports.json` and each port's `CHANGELOG.md` for current
versions rather than relying on a copied table.

## 2. Reporting a vulnerability

Report a vulnerability privately through GitHub's private vulnerability
reporting:

<https://github.com/syntax1269/I2C-microSD-Expansion/security/advisories/new>

You can also open the repository's **Security** tab and select **Report a
vulnerability**. Do not open a public issue for an unfixed vulnerability.

Include the affected library, port or document, its version, the protocol
revision and firmware banner if relevant, and the steps or proof of concept that
reproduce the issue. Describe the impact, including whether physical hardware or
stored data is at risk.

## 3. What to expect

Reports are reviewed on a best-effort basis. We will acknowledge the report,
assess its impact, and coordinate disclosure after a fix or release is
available. There is no rigid response or fix deadline. Reporters are credited
in the advisory or release notes if they wish.

## 4. Scope

This policy covers the host libraries in this repository, the protocol
documentation, and the repository's export and publishing scripts and
workflows. Physical-hardware safety issues are also in scope, including
electrical-limit violations, destructive commands and raw-mode ownership
hazards.

The module firmware is not part of this repository. Report suspected firmware
vulnerabilities through the same private channel and include the firmware
version from the module's `version()` banner.

## 5. Handling secrets and logs

Do not include access tokens, passwords, personal data or private
infrastructure identifiers in a report, issue or pull request. Remove serial
port names, machine paths and other local identifiers from logs before sharing
them. Public advisories and release notes describe the affected product and the
fix without exposing reporter secrets.
