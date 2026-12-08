#!/usr/bin/env python3
"""Writes versions.json: the newest release of every tool in tools.json, and of Collector itself.

Run by the GitHub Action "Versions" every 15 minutes, signed in with the repository's own token (GitHub allows
that thousands of requests an hour). Collector reads the result as one plain file from raw.githubusercontent.com,
so its users no longer run into GitHub's limit of 60 API requests an hour per internet connection.

    GH_TOKEN=... python3 tools/make_versions.py versions.json
"""
import json, os, sys, time, urllib.request

OWNER = "dmajorsound"
TOKEN = os.environ.get("GH_TOKEN", "")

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

def main(out):
    tools = json.load(open(os.path.join(os.path.dirname(__file__), "..", "tools.json"), encoding="utf-8"))["tools"]
    result = {"schema": 1, "generated": int(time.time()), "tools": {}}
    for t in tools:
        try:
            rel = newest_release(t["repo"])
            if rel:
                result["tools"][t["id"]] = rel
        except Exception as e:                      # one tool without an answer doesn't stop the others
            print(f"{t['id']}: {e}", file=sys.stderr)
    try:
        rel = newest_release("Collector")
        if rel:
            result["collector"] = rel
    except Exception as e:
        print(f"collector: {e}", file=sys.stderr)
    if not result["tools"]:
        sys.exit("no tool answered - versions.json not written")
    with open(out, "w", encoding="utf-8") as f:
        json.dump(result, f, indent=1, sort_keys=True)
        f.write("\n")
    print(", ".join(f"{k} {v['tag']}" for k, v in sorted(result["tools"].items())))

if __name__ == "__main__":
    main(sys.argv[1] if len(sys.argv) > 1 else "versions.json")
