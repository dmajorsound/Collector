#!/usr/bin/env python3
"""Writes versions.json: the newest release of every tool in tools.json, and of Collector itself.

Run by the GitHub Action "Versions" every 15 minutes, signed in with the repository's own token (GitHub allows
that thousands of requests an hour). Collector reads the result as one plain file from raw.githubusercontent.com,
so its users no longer run into GitHub's limit of 60 API requests an hour per internet connection.

Why (2026-12-08, bug: "No answer from GitHub" for every tool, Collector 1.3): Collector and the tools' own update
checks shared those 60 requests, and at a school all computers share one connection.

Next to versions.json it writes releases/<Repo>.json for every app, in the same shape as GitHub's API answer
(https://api.github.com/repos/dmajorsound/<Repo>/releases?per_page=1): a list with the newest release, its "tag_name",
"html_url" and "assets". The update notes inside the tools (Ahh!, Alfred, Binocular, OLAAF, AAFugo, MARK, Separator,
Assembler) read that file instead of the API, so they need no new reader and never count against the limit.
(2026-12-10, commit ba36a8e. Switching the tools over is still open and belongs in their own projects.)

    GH_TOKEN=... python3 tools/make_versions.py out/versions.json     (also writes out/releases/*.json)
"""
import json, os, sys, time, urllib.request

OWNER = "dmajorsound"
TOKEN = os.environ.get("GH_TOKEN", "")

# Apps that are not in tools.json (Collector doesn't install them) but have their own update note. They are listed
# under "apps" in versions.json, so Collector and Assembler, which read "tools", never see them.
# (2026-12-10: AAFugo, MARK, Separator, Assembler are left out of tools.json on purpose until they are released.)
APPS = {"assembler": "Assembler", "aafugo": "AAFugo", "mark": "Mark", "separator": "Separator"}

def newest_release(repo):
    """The newest release (betas included, like Collector and the tools' own update notes)."""
    req = urllib.request.Request(f"https://api.github.com/repos/{OWNER}/{repo}/releases?per_page=1",
                                 headers={"Accept": "application/vnd.github+json", "User-Agent": "Collector versions",
                                          **({"Authorization": f"Bearer {TOKEN}"} if TOKEN else {})})
    with urllib.request.urlopen(req, timeout=30) as r:
        data = json.load(r)
    if not data:
        return None
    rel = data[0]
    files = []
    for a in rel.get("assets", []):
        files.append({"url": a["browser_download_url"], "size": a["size"]})
    return {"tag": rel["tag_name"], "page": rel["html_url"], "files": files}

def api_shape(rel):
    """The same release as GitHub's API would answer it (a list with one release), for the update notes in the tools."""
    assets = [{"name": f["url"].rsplit("/", 1)[-1], "browser_download_url": f["url"], "size": f["size"]}
              for f in rel["files"]]
    return [{"tag_name": rel["tag"], "html_url": rel["page"], "assets": assets}]

def repo_of(rel):
    """'Ahhh' from 'https://github.com/dmajorsound/Ahhh/releases/tag/v1.5.4' (the name GitHub knows the repository by)."""
    return rel["page"].split("/")[4]

def main(out):
    tools = json.load(open(os.path.join(os.path.dirname(__file__), "..", "tools.json"), encoding="utf-8"))["tools"]
    result = {"schema": 1, "generated": int(time.time()), "tools": {}, "apps": {}}
    for t in tools:
        try:
            rel = newest_release(t["repo"])
            if rel:
                result["tools"][t["id"]] = rel
        except Exception as e:                      # one tool without an answer doesn't stop the others
            print(f"{t['id']}: {e}", file=sys.stderr)
    for app_id, repo in APPS.items():
        try:
            rel = newest_release(repo)
            if rel:
                result["apps"][app_id] = rel
        except Exception as e:
            print(f"{app_id}: {e}", file=sys.stderr)
    try:
        rel = newest_release("Collector")
        if rel:
            result["collector"] = rel
    except Exception as e:
        print(f"collector: {e}", file=sys.stderr)
    if not result["tools"]:
        sys.exit("no tool answered - versions.json not written")

    out_dir = os.path.dirname(os.path.abspath(out))
    os.makedirs(os.path.join(out_dir, "releases"), exist_ok=True)
    everything = list(result["tools"].values()) + list(result["apps"].values())
    if "collector" in result:
        everything.append(result["collector"])
    for rel in everything:                          # releases/<Repo>.json, shaped like GitHub's API answer
        with open(os.path.join(out_dir, "releases", repo_of(rel) + ".json"), "w", encoding="utf-8") as f:
            json.dump(api_shape(rel), f, indent=1, sort_keys=True)
            f.write("\n")

    with open(out, "w", encoding="utf-8") as f:
        json.dump(result, f, indent=1, sort_keys=True)
        f.write("\n")
    print(", ".join(f"{k} {v['tag']}" for k, v in sorted({**result["tools"], **result["apps"]}.items())))

if __name__ == "__main__":
    main(sys.argv[1] if len(sys.argv) > 1 else "versions.json")
