"""Verify a trusted same-repository PR in a clean SDK worktree before publishing it."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile


def git(*args):
    return subprocess.check_output(["git", *args], text=True).strip()


def api(path):
    return json.loads(subprocess.check_output(["gh", "api", "repos/{owner}/{repo}/" + path]))


def checked_revision(number):
    pr = api(f"pulls/{number}")
    base, head = pr["base"]["sha"], pr["head"]["sha"]
    if (pr["state"] != "open" or pr["draft"] or pr["base"]["ref"] != "dev"
            or pr["head"]["repo"]["id"] != pr["base"]["repo"]["id"]):
        raise ValueError("Expected an open, ready, same-repository PR targeting dev")
    runs = api(f"actions/runs?event=pull_request&head_sha={head}&per_page=100")["workflow_runs"]
    matching = [r for r in runs if r["path"] == ".github/workflows/dev-acceptance.yml"
                and any(p["number"] == number and p["base"]["sha"] == base
                        and p["head"]["sha"] == head for p in r["pull_requests"])]
    if not matching:
        raise ValueError("No Dev acceptance run for this exact head and dev base")
    run = max(matching, key=lambda r: r["id"])
    jobs = api(f"actions/runs/{run['id']}/jobs?filter=latest")["jobs"]
    if (run["conclusion"] != "success" or not any(
            j["name"] == "Dev behavior" and j["conclusion"] == "success" for j in jobs)):
        raise ValueError(f"Dev acceptance {run['status']}/{run['conclusion']}: {run['html_url']}")
    sdk_passed = any(j["name"] == "Full SDK release" and j["conclusion"] == "success" for j in jobs)
    return base, head, sdk_passed


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("pr", type=int)
    parser.add_argument("--merge", action="store_true", help="Publish the exact validated merge commit to dev")
    args = parser.parse_args()
    base, head, sdk_passed = checked_revision(args.pr)
    git("fetch", "--no-tags", "origin", f"refs/pull/{args.pr}/merge")
    merge = git("rev-parse", "FETCH_HEAD")
    if git("show", "-s", "--format=%P", merge).split() != [base, head]:
        raise ValueError("PR merge revision or dev changed; obtain a fresh check")
    if not sdk_passed:
        root = Path(git("rev-parse", "--show-toplevel"))
        (root / "runs").mkdir(exist_ok=True)
        work = Path(tempfile.mkdtemp(prefix="dev-ci-", dir=root / "runs"))
        git("worktree", "add", "--detach", str(work), merge)
        print(f"Release validation: {merge} in {work}", flush=True)
        environment = os.environ.copy()
        for key in ("GH_TOKEN", "GITHUB_TOKEN", "GH_ENTERPRISE_TOKEN", "GITHUB_ENTERPRISE_TOKEN"):
            environment.pop(key, None)
        subprocess.run(["pwsh", "-NoProfile", "-File", "./tools/ci/verify-release.ps1", "-Base", base],
                       cwd=work, env=environment, check=True)
        git("worktree", "remove", "--force", str(work))
    if args.merge:
        if checked_revision(args.pr)[:2] != (base, head) or git("ls-remote", "origin", "refs/heads/dev").split()[0] != base:
            raise ValueError("PR or dev changed during validation")
        # A concurrent divergent dev update makes this ordinary fast-forward push fail.
        git("push", "origin", f"{merge}:refs/heads/dev")
    print(f"Verified {merge}" + (" and published to dev" if args.merge else ""))


if __name__ == "__main__":
    try:
        main()
    except (ValueError, subprocess.CalledProcessError) as error:
        raise SystemExit(str(error))
