#!/usr/bin/env python3
"""Compute the next gcs/vX.Y.Z SemVer tag from Conventional Commits."""

from __future__ import annotations

import argparse
import re
import subprocess
import sys

TAG_PREFIX = "gcs/v"
SEMVER_RE = re.compile(r"^gcs/v(\d+)\.(\d+)\.(\d+)$")
BREAKING_SUBJECT_RE = re.compile(r"^[a-z]+(?:\([^)]+\))?!:")
BREAKING_BODY_RE = re.compile(r"^BREAKING[ -]CHANGE:", re.MULTILINE)
FEAT_RE = re.compile(r"^feat(?:\([^)]+\))?:")
PATCH_RE = re.compile(r"^(?:fix|perf|revert)(?:\([^)]+\))?:")

BUMP_PRIORITY = {"none": 0, "patch": 1, "minor": 2, "major": 3}


def parse_tag(tag: str) -> tuple[int, int, int]:
    match = SEMVER_RE.match(tag.strip())
    if not match:
        raise ValueError(f"Tag '{tag}' does not match '{TAG_PREFIX}X.Y.Z'")
    return int(match.group(1)), int(match.group(2)), int(match.group(3))


def classify_commit(subject: str, body: str = "") -> str:
    subject = subject.strip()
    if BREAKING_SUBJECT_RE.match(subject) or BREAKING_BODY_RE.search(body):
        return "major"
    if FEAT_RE.match(subject):
        return "minor"
    if PATCH_RE.match(subject):
        return "patch"
    return "none"


def determine_bump(commits: list[tuple[str, str]]) -> str:
    highest = "none"
    for subject, body in commits:
        level = classify_commit(subject, body)
        if BUMP_PRIORITY[level] > BUMP_PRIORITY[highest]:
            highest = level
    return highest


def compute_next_tag(last_tag: str, bump: str) -> str:
    if bump == "none":
        return ""
    if not last_tag:
        return f"{TAG_PREFIX}1.0.0"
    major, minor, patch = parse_tag(last_tag)
    if bump == "major":
        return f"{TAG_PREFIX}{major + 1}.0.0"
    if bump == "minor":
        return f"{TAG_PREFIX}{major}.{minor + 1}.0"
    if bump == "patch":
        return f"{TAG_PREFIX}{major}.{minor}.{patch + 1}"
    raise ValueError(f"Unknown bump level: {bump}")


def git_output(args: list[str], cwd: str | None = None) -> str:
    result = subprocess.run(
        ["git", *args],
        cwd=cwd,
        check=True,
        text=True,
        capture_output=True,
    )
    return result.stdout.strip()


def find_latest_tag(cwd: str | None = None) -> str:
    raw = git_output(["tag", "-l", f"{TAG_PREFIX}*", "--sort=-v:refname", "--merged", "HEAD"], cwd=cwd)
    for line in raw.splitlines():
        candidate = line.strip()
        if SEMVER_RE.match(candidate):
            return candidate
    return ""


def head_already_tagged(cwd: str | None = None) -> bool:
    raw = git_output(["tag", "--points-at", "HEAD", "--list", f"{TAG_PREFIX}*"], cwd=cwd)
    return any(SEMVER_RE.match(line.strip()) for line in raw.splitlines())


def read_commits_since(last_tag: str, cwd: str | None = None) -> list[tuple[str, str]]:
    rev_range = f"{last_tag}..HEAD" if last_tag else "HEAD"
    raw = git_output(["log", rev_range, "--format=%s%x1f%b%x1e"], cwd=cwd)
    commits: list[tuple[str, str]] = []
    for record in raw.split("\x1e"):
        record = record.strip()
        if not record:
            continue
        subject, _, body = record.partition("\x1f")
        commits.append((subject.strip(), body.strip()))
    return commits


def main() -> int:
    parser = argparse.ArgumentParser(description="Compute next gcs/vX.Y.Z SemVer tag.")
    parser.add_argument("--repo", default=None, help="Path to git repository")
    parser.add_argument("--github-output", default=None, help="Path to $GITHUB_OUTPUT file")
    args = parser.parse_args()

    if head_already_tagged(args.repo):
        outputs = {"should_tag": "false", "reason": "head_already_tagged", "last_tag": find_latest_tag(args.repo), "bump": "none", "next_tag": ""}
    else:
        last_tag = find_latest_tag(args.repo)
        commits = read_commits_since(last_tag, args.repo)
        bump = determine_bump(commits)
        next_tag = compute_next_tag(last_tag, bump)
        outputs = {
            "should_tag": "true" if next_tag else "false",
            "reason": "conventional_commits" if next_tag else "no_releasable_commits",
            "last_tag": last_tag,
            "bump": bump,
            "next_tag": next_tag,
        }

    for key, value in outputs.items():
        print(f"{key}={value}")
    if args.github_output:
        with open(args.github_output, "a", encoding="utf-8") as fh:
            for key, value in outputs.items():
                fh.write(f"{key}={value}\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
