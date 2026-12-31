#!/usr/bin/env python3
"""Prepare GitHub Release metadata from CHANGELOG.md and archive it after release."""

from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path

H2_RE = re.compile(r"^##[ \t]+(.+?)[ \t]*$", re.MULTILINE)
COMMENT_RE = re.compile(r"<!--.*?-->", re.DOTALL)
VERSION_RE = re.compile(r'^set\(PROJECT_VER[ \t]+"([^"]+)"\)[ \t]*$', re.MULTILINE)
UNRELEASED_TITLES = {"未发布", "unreleased"}
EMPTY_UNRELEASED_BODY = (
    "<!-- 在此记录下一次发布的内容；发布工作流会将其写入 Release notes。 -->"
)


class ReleaseNotesError(RuntimeError):
    """Raised when the changelog cannot be used for a release."""


def _read_text(path: Path) -> str:
    try:
        return path.read_text(encoding="utf-8")
    except OSError as exc:
        raise ReleaseNotesError(f"无法读取 {path}: {exc}") from exc


def read_project_version(path: Path) -> str:
    match = VERSION_RE.search(_read_text(path))
    if not match or not match.group(1).strip():
        raise ReleaseNotesError(f'{path} 中找不到 set(PROJECT_VER "x.y.z")')
    version = match.group(1).strip()
    if "\n" in version or "\r" in version:
        raise ReleaseNotesError("项目版本号不能包含换行")
    return version


def _unreleased_section(text: str) -> tuple[re.Match[str], int]:
    headings = list(H2_RE.finditer(text))
    for index, heading in enumerate(headings):
        title = heading.group(1).strip().strip("[]").strip().lower()
        if title not in UNRELEASED_TITLES:
            continue
        end = headings[index + 1].start() if index + 1 < len(headings) else len(text)
        return heading, end
    raise ReleaseNotesError(
        "CHANGELOG.md 中找不到 `## 未发布`（或 `## [Unreleased]`）一节"
    )


def _clean_notes(raw: str) -> str:
    return COMMENT_RE.sub("", raw).replace("\r\n", "\n").replace("\r", "\n").strip()


def extract_unreleased_notes(changelog: Path) -> str:
    text = _read_text(changelog)
    heading, end = _unreleased_section(text)
    notes = _clean_notes(text[heading.end():end])
    if not notes:
        raise ReleaseNotesError(
            "CHANGELOG.md 的“未发布”为空；请先记录本次改动，再运行发布工作流"
        )
    return notes


def format_title(version: str, tag: str) -> str:
    return f"{version}（{tag}）"


def prepare_release(
    version_file: Path, changelog: Path, tag: str, notes_file: Path
) -> tuple[str, str]:
    version = read_project_version(version_file)
    if not tag.strip() or "\n" in tag or "\r" in tag:
        raise ReleaseNotesError("发布标签不能为空或包含换行")
    notes = extract_unreleased_notes(changelog)
    title = format_title(version, tag.strip())
    notes_file.parent.mkdir(parents=True, exist_ok=True)
    notes_file.write_text(notes + "\n", encoding="utf-8", newline="\n")
    return title, version


def archive_unreleased(changelog: Path, version: str, tag: str) -> None:
    text = _read_text(changelog)
    heading, end = _unreleased_section(text)
    notes = _clean_notes(text[heading.end():end])
    if not notes:
        raise ReleaseNotesError("CHANGELOG.md 的“未发布”为空，无法归档")
    title = format_title(version, tag.strip())
    prefix = text[: heading.start()].rstrip()
    remainder = text[end:].lstrip()
    updated = f"{prefix}\n\n## 未发布\n\n{EMPTY_UNRELEASED_BODY}\n\n## {title}\n\n{notes}\n"
    if remainder:
        updated += f"\n{remainder.rstrip()}\n"
    else:
        updated = updated.rstrip() + "\n"
    changelog.write_text(updated, encoding="utf-8", newline="\n")


def append_github_output(path: Path, values: dict[str, str]) -> None:
    with path.open("a", encoding="utf-8", newline="\n") as output:
        for key, value in values.items():
            if "\n" in value or "\r" in value:
                raise ReleaseNotesError(f"GitHub 输出 {key} 不能包含换行")
            output.write(f"{key}={value}\n")


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(description=__doc__)
    subparsers = parser.add_subparsers(dest="command", required=True)

    prepare = subparsers.add_parser("prepare", help="生成 Release 标题和 notes")
    prepare.add_argument("--version-file", type=Path, required=True)
    prepare.add_argument("--changelog", type=Path, required=True)
    prepare.add_argument("--tag", required=True)
    prepare.add_argument("--notes-file", type=Path, required=True)
    prepare.add_argument("--github-output", type=Path)

    finalize = subparsers.add_parser("finalize", help="把未发布内容归档到版本标题")
    finalize.add_argument("--version-file", type=Path, required=True)
    finalize.add_argument("--changelog", type=Path, required=True)
    finalize.add_argument("--tag", required=True)
    return parser


def main() -> int:
    args = build_parser().parse_args()
    try:
        if args.command == "prepare":
            title, version = prepare_release(
                args.version_file, args.changelog, args.tag, args.notes_file
            )
            if args.github_output:
                append_github_output(
                    args.github_output,
                    {
                        "title": title,
                        "version": version,
                        "notes_path": str(args.notes_file.resolve()),
                    },
                )
            print(f"Release title: {title}")
            print(f"Release notes: {args.notes_file}")
        else:
            version = read_project_version(args.version_file)
            archive_unreleased(args.changelog, version, args.tag)
            print(f"Archived release {format_title(version, args.tag.strip())} in {args.changelog}")
    except ReleaseNotesError as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
