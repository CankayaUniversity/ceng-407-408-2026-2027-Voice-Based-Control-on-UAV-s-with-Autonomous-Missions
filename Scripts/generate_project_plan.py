#!/usr/bin/env python3
"""Generate Wiki Project-Plan.md from GitHub Issues and Milestones (PRs excluded)."""

from __future__ import annotations

import argparse
import datetime as dt
import json
import os
import re
import sys
import urllib.request
from typing import Any

ASSIGNEE_NAMES = {
    "baftii": "Bartu Özcan",
    "cekicEfe": "Efe Çekiç",
    "aybarstecimer": "Aybars Tecimer",
    "smossh": "Sümeyye Gültekin",
    "PGZTYB": "Mehmet Ekin Yıldırım",
}

# Issue numbers explicitly excluded (e.g. duplicate/erroneous issues pending deletion).
EXCLUDED_ISSUES = {101}


def github_get_all(url: str, token: str) -> list[dict[str, Any]]:
    results: list[dict[str, Any]] = []
    page = 1
    while True:
        sep = "&" if "?" in url else "?"
        req = urllib.request.Request(
            f"{url}{sep}per_page=100&page={page}",
            headers={
                "Accept": "application/vnd.github+json",
                "Authorization": f"Bearer {token}",
                "X-GitHub-Api-Version": "2022-11-28",
                "User-Agent": "uav-project-plan-sync",
            },
        )
        with urllib.request.urlopen(req, timeout=30) as resp:
            batch = json.loads(resp.read().decode("utf-8"))
        if not batch:
            break
        results.extend(batch)
        if len(batch) < 100:
            break
        page += 1
    return results


def parse_date_field(body: str, key: str) -> str | None:
    m = re.search(rf"(?im)^\s*{key}\s*:\s*(\d{{4}}-\d{{2}}-\d{{2}})\b", body)
    return m.group(1) if m else None


def parse_story_points(body: str) -> str:
    m = re.search(r"###\s*Estimated Story Points\s+(\d+)", body, re.IGNORECASE)
    return m.group(1) if m else "-"


def parse_parent(body: str) -> tuple[str | None, int | None]:
    m = re.search(r"(?:Parent\s+(Epic|Requirement))[\s\S]*?#(\d+)", body, re.IGNORECASE)
    if m:
        return m.group(1).capitalize(), int(m.group(2))
    return None, None


def parse_req_codes(body: str) -> list[str]:
    return sorted(set(re.findall(r"REQ-CORE-\d+", body)))


def clean_title(title: str) -> str:
    return re.sub(r"^\[(EPIC|REQ|TASK|BUG|FIX)\]:\s*", "", title, flags=re.IGNORECASE).strip()


def sanitize_mermaid(text: str, max_len: int = 44) -> str:
    # Mermaid Gantt uses ':' as a delimiter; strip it and trim long labels.
    cleaned = text.replace(":", " -").replace("\n", " ").replace("|", "/")
    cleaned = re.sub(r"\s+", " ", cleaned).strip()
    return cleaned if len(cleaned) <= max_len else cleaned[: max_len - 1].rstrip() + "…"


def format_assignees(assignees: list[dict[str, Any]]) -> str:
    if not assignees:
        return "Atanacak"
    names = [ASSIGNEE_NAMES.get(a["login"], f"@{a['login']}") for a in assignees]
    return ", ".join(names)


def issue_type(labels: set[str], title: str) -> str:
    if "Epic" in labels or title.upper().startswith("[EPIC]"):
        return "Epic"
    if "Requirements" in labels or title.upper().startswith("[REQ]"):
        return "Requirement"
    if "Tasks" in labels or title.upper().startswith("[TASK]"):
        return "Task"
    if "Bug" in labels or title.upper().startswith(("[BUG]", "[FIX]")):
        return "Bug"
    if "Research" in labels:
        return "Research"
    if "Feature" in labels:
        return "Feature"
    if "Documantation" in labels or "Documentation" in labels:
        return "Doc"
    return "Other"


ISSUE_FIELDS_QUERY = """
query($owner: String!, $repo: String!, $cursor: String) {
  repository(owner: $owner, name: $repo) {
    issues(first: 100, after: $cursor, orderBy: {field: CREATED_AT, direction: ASC}) {
      pageInfo { hasNextPage endCursor }
      nodes {
        number
        issueFieldValues(first: 20) {
          nodes {
            ... on IssueFieldDateValue {
              value
              field { ... on IssueFieldDate { name } }
            }
          }
        }
      }
    }
  }
}
"""


def fetch_issue_field_dates(owner: str, repo: str, token: str) -> dict[int, tuple[str | None, str | None]]:
    """Fetch native GitHub Issue Field dates (Start date / Target date) via GraphQL."""
    dates: dict[int, tuple[str | None, str | None]] = {}
    cursor: str | None = None
    while True:
        payload = json.dumps(
            {"query": ISSUE_FIELDS_QUERY, "variables": {"owner": owner, "repo": repo, "cursor": cursor}}
        ).encode("utf-8")
        req = urllib.request.Request(
            "https://api.github.com/graphql",
            data=payload,
            headers={
                "Accept": "application/vnd.github+json",
                "Authorization": f"Bearer {token}",
                "Content-Type": "application/json",
                "User-Agent": "uav-project-plan-sync",
            },
            method="POST",
        )
        with urllib.request.urlopen(req, timeout=30) as resp:
            data = json.loads(resp.read().decode("utf-8"))
        if data.get("errors"):
            # Fall back gracefully if a token lacks access to org issue fields.
            print(f"WARN: GraphQL issueFieldValues error: {data['errors']}", file=sys.stderr)
            return dates
        conn = data["data"]["repository"]["issues"]
        for node in conn["nodes"]:
            s_val, e_val = None, None
            for fv in node.get("issueFieldValues", {}).get("nodes", []):
                fname = (fv.get("field") or {}).get("name", "").lower()
                val = fv.get("value")
                if fname == "start date" and val:
                    s_val = val[:10]
                elif fname == "target date" and val:
                    e_val = val[:10]
            if s_val or e_val:
                dates[int(node["number"])] = (s_val, e_val)
        if not conn["pageInfo"]["hasNextPage"]:
            break
        cursor = conn["pageInfo"]["endCursor"]
    return dates


def resolve_dates(
    issue: dict[str, Any],
    field_dates: dict[int, tuple[str | None, str | None]] | None = None,
) -> tuple[str, str]:
    body = issue.get("body") or ""
    state = (issue.get("state") or "open").lower()
    created = (issue.get("created_at") or issue.get("createdAt") or "")[:10]
    closed = (issue.get("closed_at") or issue.get("closedAt") or "")[:10]
    ms = issue.get("milestone") or {}
    ms_due = (ms.get("due_on") or ms.get("dueOn") or "")[:10]

    nf_start, nf_end = (field_dates or {}).get(issue["number"], (None, None))
    body_start = parse_date_field(body, "Start")
    body_end = parse_date_field(body, "End")

    start = nf_start or body_start or created or dt.date.today().isoformat()
    if nf_end:
        end = nf_end
    elif body_end:
        end = body_end
    elif state == "closed" and closed:
        end = closed
    elif ms_due:
        end = ms_due
    else:
        end = start

    if end < start:
        end = start
    return start, end


def generate_markdown(
    issues: list[dict[str, Any]],
    milestones: list[dict[str, Any]],
    repo_url: str,
    field_dates: dict[int, tuple[str | None, str | None]] | None = None,
) -> str:
    # Filter out Pull Requests and explicitly excluded/duplicate issues.
    filtered: list[dict[str, Any]] = []
    for iss in issues:
        if "pull_request" in iss:
            continue
        if iss["number"] in EXCLUDED_ISSUES:
            continue
        labels = {lb["name"] for lb in iss.get("labels", [])}
        if "duplicate" in {l.lower() for l in labels}:
            continue
        filtered.append(iss)

    by_num = {iss["number"]: iss for iss in filtered}
    req_codes_by_num = {iss["number"]: parse_req_codes(iss.get("body") or "") for iss in filtered}

    rows: list[dict[str, Any]] = []
    for iss in filtered:
        num = iss["number"]
        body = iss.get("body") or ""
        labels = {lb["name"] for lb in iss.get("labels", [])}
        state = (iss.get("state") or "open").lower()
        kind = issue_type(labels, iss["title"])
        start, end = resolve_dates(iss, field_dates)
        parent_kind, parent_num = parse_parent(body)

        # Build requirement reference column.
        req_parts: list[str] = []
        if parent_num is not None:
            req_parts.append(f"[#{parent_num}]({repo_url}/issues/{parent_num})")
        own_reqs = req_codes_by_num.get(num, [])
        if own_reqs:
            req_parts.append(", ".join(own_reqs[:4]) + ("…" if len(own_reqs) > 4 else ""))
        elif parent_num in req_codes_by_num and req_codes_by_num[parent_num]:
            preqs = req_codes_by_num[parent_num]
            req_parts.append(", ".join(preqs[:3]) + ("…" if len(preqs) > 3 else ""))
        elif iss.get("milestone"):
            req_parts.append(f"M#{iss['milestone']['number']}")
        req_str = " / ".join(req_parts) if req_parts else "-"

        ms_num = iss["milestone"]["number"] if iss.get("milestone") else None
        ms_title = iss["milestone"]["title"] if iss.get("milestone") else "Milestone Dışı / Altyapı"

        rows.append(
            {
                "number": num,
                "code": f"[#{num}]({repo_url}/issues/{num})",
                "kind": kind,
                "title": clean_title(iss["title"]).replace("|", "/"),
                "sp": parse_story_points(body),
                "assignees": format_assignees(iss.get("assignees") or []),
                "req": req_str,
                "start": start,
                "end": end,
                "state": state,
                "status": "Tamamlandı" if state == "closed" else "Açık",
                "ms_num": ms_num,
                "ms_title": ms_title,
                "parent_num": parent_num,
            }
        )

    # Sort single unified table by ascending issue number for clean sequential reading.
    rows.sort(key=lambda r: r["number"])

    now_utc = dt.datetime.now(dt.timezone.utc).strftime("%Y-%m-%d %H:%M UTC")
    lines: list[str] = [
        "# Project Plan",
        "",
        f"> *GitHub Actions tarafından issue ve milestone verilerinden otomatik üretilmiştir — Son güncelleme: {now_utc}*",
        "",
        "## 1. Milestone Özeti",
        "",
        "| Milestone | Başlangıç | Bitiş (Due) | Durum (Kapalı / Toplam) |",
        "| :--- | :---: | :---: | :---: |",
    ]

    sorted_ms = sorted(
        milestones,
        key=lambda m: (m.get("due_on") or "9999-12-31", m["number"]),
    )
    for ms in sorted_ms:
        m_num = ms["number"]
        m_rows = [r for r in rows if r["ms_num"] == m_num]
        m_non_epic = [r for r in m_rows if r["kind"] != "Epic"]
        m_start = min((r["start"] for r in (m_non_epic or m_rows)), default="-")
        m_due = (ms.get("due_on") or "-")[:10]
        closed_cnt = sum(1 for r in m_rows if r["state"] == "closed")
        total_cnt = len(m_rows)
        lines.append(f"| **#{m_num}** {ms['title']} | `{m_start}` | `{m_due}` | {closed_cnt} / {total_cnt} |")

    today_str = dt.date.today().isoformat()

    def gantt_tag(row: dict[str, Any], start: str) -> str:
        if row["state"] == "closed":
            return "done, "
        if row["kind"] == "Bug":
            return "crit, "
        if start <= today_str:
            return "active, "
        return ""

    # Mermaid Gantt 1: Master Overview (Requirements only, grouped by Milestone).
    lines += [
        "",
        "## 2. Gantt Şemaları",
        "",
        "### 2.1 Genel Özet (Gereksinimler Seviyesi)",
        "",
        "```mermaid",
        "gantt",
        "    title Proje Genel Zaman Çizelgesi (Gereksinimler)",
        "    dateFormat YYYY-MM-DD",
        "    axisFormat %Y-%m",
    ]

    for ms in sorted_ms:
        m_num = ms["number"]
        reqs = [r for r in rows if r["ms_num"] == m_num and r["kind"] == "Requirement"]
        if not reqs:
            continue
        reqs.sort(key=lambda r: (r["start"], r["end"], r["number"]))
        lines.append(f"    section M#{m_num} {sanitize_mermaid(ms['title'], 36)}")
        for r in reqs:
            r_start, r_end = r["start"], r["end"]
            children = [c for c in rows if c["parent_num"] == r["number"]]
            if children:
                r_start = min(c["start"] for c in children)
                r_end = max(c["end"] for c in children)
            tag = gantt_tag(r, r_start)
            duration_or_end = "1d" if r_start == r_end else r_end
            label = sanitize_mermaid(f"#{r['number']} {r['title']}", 48)
            lines.append(f"    {label} :{tag}o{r['number']}, {r_start}, {duration_or_end}")
        m_due = (ms.get("due_on") or "")[:10]
        if m_due:
            lines.append(f"    M#{m_num} Hedef Teslim :milestone, m{m_num}, {m_due}, 0d")

    lines.append("```")

    # Mermaid Gantt 2+: Per-Milestone detailed Task-level Gantt charts (all non-Epic/non-Req items).
    lines += ["", "### 2.2 Milestone Bazlı Detaylı Görev (Task) Gantt Şemaları"]

    for ms in sorted_ms:
        m_num = ms["number"]
        m_tasks = [r for r in rows if r["ms_num"] == m_num and r["kind"] not in {"Epic", "Requirement"}]
        if not m_tasks:
            continue
        lines += [
            "",
            f"#### Milestone #{m_num} — {ms['title']}",
            "",
            "```mermaid",
            "gantt",
            f"    title M#{m_num} {sanitize_mermaid(ms['title'], 50)}",
            "    dateFormat YYYY-MM-DD",
            "    axisFormat %Y-%m-%d",
        ]

        # Group tasks by parent Requirement section inside this milestone's Gantt.
        reqs_in_ms = [r for r in rows if r["ms_num"] == m_num and r["kind"] == "Requirement"]
        reqs_in_ms.sort(key=lambda r: (r["start"], r["number"]))
        placed: set[int] = set()

        for req in reqs_in_ms:
            req_children = [t for t in m_tasks if t["parent_num"] == req["number"]]
            if not req_children:
                continue
            lines.append(f"    section REQ #{req['number']} {sanitize_mermaid(req['title'], 36)}")
            for t in sorted(req_children, key=lambda x: (x["start"], x["end"], x["number"])):
                placed.add(t["number"])
                tag = gantt_tag(t, t["start"])
                duration_or_end = "1d" if t["start"] == t["end"] else t["end"]
                label = sanitize_mermaid(f"#{t['number']} {t['title']}", 50)
                lines.append(f"    {label} :{tag}t{t['number']}, {t['start']}, {duration_or_end}")

        remaining = [t for t in m_tasks if t["number"] not in placed]
        if remaining:
            lines.append("    section Bağımsız Görevler / Bug / Araştırma")
            for t in sorted(remaining, key=lambda x: (x["start"], x["end"], x["number"])):
                tag = gantt_tag(t, t["start"])
                duration_or_end = "1d" if t["start"] == t["end"] else t["end"]
                label = sanitize_mermaid(f"#{t['number']} {t['title']}", 50)
                lines.append(f"    {label} :{tag}t{t['number']}, {t['start']}, {duration_or_end}")

        m_due = (ms.get("due_on") or "")[:10]
        if m_due:
            lines.append(f"    M#{m_num} Hedef Teslim :milestone, md{m_num}, {m_due}, 0d")
        lines.append("```")

    other_items = [r for r in rows if r["ms_num"] is None and r["kind"] not in {"Epic", "Requirement"}]
    if other_items:
        lines += [
            "",
            "#### Milestone Dışı — Altyapı, Kurulum ve Dokümantasyon",
            "",
            "```mermaid",
            "gantt",
            "    title Altyapı, Kurulum ve Dokümantasyon",
            "    dateFormat YYYY-MM-DD",
            "    axisFormat %Y-%m-%d",
            "    section Altyapı & Diğer İşler",
        ]
        for t in sorted(other_items, key=lambda x: (x["start"], x["end"], x["number"])):
            tag = gantt_tag(t, t["start"])
            duration_or_end = "1d" if t["start"] == t["end"] else t["end"]
            label = sanitize_mermaid(f"#{t['number']} {t['title']}", 50)
            lines.append(f"    {label} :{tag}t{t['number']}, {t['start']}, {duration_or_end}")
        lines.append("```")

    lines += [
        "",
        "## 3. Tüm İş Paketleri ve Görevler",
        "",
        "| Task Kodu | Tür | Açıklaması | Story Point | Atanan Kişi | Bağlı Gereksinim | Başlangıç | Bitiş | Durum |",
        "| :--- | :--- | :--- | :---: | :--- | :--- | :---: | :---: | :--- |",
    ]

    for r in rows:
        lines.append(
            f"| {r['code']} | {r['kind']} | {r['title']} | {r['sp']} | {r['assignees']} | "
            f"{r['req']} | `{r['start']}` | `{r['end']}` | {r['status']} |"
        )

    lines.append("")
    return "\n".join(lines)


def main() -> None:
    parser = argparse.ArgumentParser(description="Generate Wiki Project-Plan.md from GitHub issues.")
    parser.add_argument("--repo", default=os.environ.get("GITHUB_REPOSITORY", ""), help="owner/repo")
    parser.add_argument("--output", required=True, help="Output markdown file path")
    parser.add_argument("--local-issues", help="Optional local JSON file of issues (offline test)")
    parser.add_argument("--local-milestones", help="Optional local JSON file of milestones (offline test)")
    args = parser.parse_args()

    field_dates: dict[int, tuple[str | None, str | None]] = {}
    if args.local_issues:
        with open(args.local_issues, encoding="utf-8") as f:
            issues = json.load(f)
        if args.local_milestones:
            with open(args.local_milestones, encoding="utf-8") as f:
                milestones = json.load(f)
        else:
            # Synthesize milestones from issue objects for offline testing.
            seen: dict[int, dict[str, Any]] = {}
            for iss in issues:
                ms = iss.get("milestone")
                if ms and ms["number"] not in seen:
                    seen[ms["number"]] = {
                        "number": ms["number"],
                        "title": ms["title"],
                        "due_on": ms.get("due_on") or ms.get("dueOn"),
                    }
            milestones = list(seen.values())
        repo_url = f"https://github.com/{args.repo or 'owner/repo'}"
    else:
        token = os.environ.get("GITHUB_TOKEN")
        if not token or not args.repo or "/" not in args.repo:
            print("GITHUB_TOKEN and --repo owner/repo (or GITHUB_REPOSITORY) are required.", file=sys.stderr)
            sys.exit(1)
        owner, repo_name = args.repo.split("/", 1)
        api_base = f"https://api.github.com/repos/{args.repo}"
        issues = github_get_all(f"{api_base}/issues?state=all", token)
        milestones = github_get_all(f"{api_base}/milestones?state=all", token)
        field_dates = fetch_issue_field_dates(owner, repo_name, token)
        repo_url = f"https://github.com/{args.repo}"

    md = generate_markdown(issues, milestones, repo_url, field_dates)
    with open(args.output, "w", encoding="utf-8") as f:
        f.write(md)
    print(f"Wrote {args.output} ({len(md)} bytes)")


if __name__ == "__main__":
    main()
