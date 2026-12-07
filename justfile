# ShapeLogic. `just` lists the recipes.
# Builds go to build/<preset> (see CMakePresets.json).

set shell := ["bash", "-uc"]

default:
    @just --list

# Configure and build a preset (dev, release, asan, tsan); one build of a preset at a time (build/<preset>.lock)
build preset="dev":
    #!/usr/bin/env bash
    set -euo pipefail
    # Sessions side by side share build/<preset>: a second build of the
    # preset waits for the first. The lock is the system's on the open file
    # (flock, taken through python3: macOS has no flock command), held by
    # this recipe's shell and the build it starts, so it goes with them
    # however they end: no lock is ever left behind to be taken over. Where
    # python3 has no fcntl (Windows) the build runs without the lock.
    mkdir -p build
    lock="build/{{preset}}.lock"
    # (the lock of this recipe's first version was a folder)
    [ -d "$lock" ] && rm -rf "$lock"
    if python3 -c 'import fcntl' 2>/dev/null; then
      exec 9>> "$lock"
      if ! python3 -c 'import fcntl; fcntl.flock(9, fcntl.LOCK_EX | fcntl.LOCK_NB)' 2>/dev/null; then
        echo "waiting for another build of {{preset}} ($lock)" >&2
        python3 -c 'import fcntl; fcntl.flock(9, fcntl.LOCK_EX)'
      fi
    fi
    cmake --preset {{preset}} > /dev/null
    cmake --build --preset {{preset}}

# Unit and contract tests, without the [slow] cases (side by side: the unit
# tests are in shards, and the contract suite runs its tests at once)
test preset="dev": (build preset)
    ctest --preset {{preset}} -LE slow -j {{num_cpus()}}

# Every test, [slow] included (run before calling a stage done)
test-all preset="dev": (build preset)
    ctest --preset {{preset}} -j {{num_cpus()}}

# Address + undefined-behavior sanitizers
test-asan: (test-all "asan")

# ThreadSanitizer: the [parallel] cases (see AGENTS.md for why the puzzle choice matters), each a
# ctest test of its own, side by side (a run that finds none fails); then the contract suite
# against the TSan-built engine
test-tsan: (build "tsan")
    TSAN_OPTIONS=halt_on_error=1 ctest --preset tsan -L parallel --no-tests=error -j {{num_cpus()}}
    TSAN_OPTIONS=halt_on_error=1 python3 tests/contract/test_engine.py --engine build/tsan/engine/shapelogic_engine

# The solver's answers against the recorded ones (tests/regression/README.md): `just regress --tier all`, `--tier sliding`, `--solver crowell`, `--threads 1`
regress *args: (build "release")
    python3 tests/regression/regress.py --cli build/release/cli/shapelogic_cli summary {{args}}

# The CLI's text output against the recorded runs, byte for byte (tests/regression/README.md)
regress-text *args: (build "release")
    python3 tests/regression/regress.py --cli build/release/cli/shapelogic_cli text {{args}}

# On request only: speed and solution counts against upstream BurrTools (../burr-tools or BURRTOOLS_DIR, built there) on every regression puzzle both can solve
burrtools-compare *args: (build "release")
    python3 tests/bench/bench.py --set corpus --repeat 3 {{args}}

# Speed benchmarks against upstream BurrTools, or two ShapeLogic builds with --session --old-bin (tests/bench/README.md)
bench *args: (build "release")
    python3 tests/bench/bench.py {{args}}

# The Python module's tests (python/tests) on a preset's module (built when Python's headers are found)
python-test preset="dev": (build preset)
    PYTHONPATH=build/{{preset}}/python python3 -m unittest discover -s python/tests -v

# The Python module's wheel in build/wheel (scikit-build-core), installed into a fresh venv and tested there
python-wheel:
    #!/usr/bin/env bash
    set -euo pipefail
    tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
    rm -rf build/wheel
    # the wheel's version: the git tag's, as CMake reads it (cmake/ProjectVersion.cmake)
    tag="${SHAPELOGIC_VERSION:-$(git describe --tags --match 'v[0-9]*' --abbrev=0 2>/dev/null || echo v0.0)}"
    sed -E 's/^v//; s/^([0-9]+\.[0-9]+)$/\1.0/' <<< "$tag" > python/VERSION
    python3 -m venv "$tmp/build" && "$tmp/build/bin/pip" -q install --upgrade pip
    "$tmp/build/bin/pip" wheel ./python -w build/wheel
    python3 -m venv "$tmp/try"
    "$tmp/try/bin/pip" -q install build/wheel/shapelogic-*.whl
    cd python/tests && "$tmp/try/bin/python" -m unittest -q

# Every test suite, one after another, with a table of what passed: `just gate`, `just gate unit regression` (groups: tests/gate.sh), `just gate all`
gate *groups:
    bash tests/gate.sh {{groups}}

# No tracked file uses a name from before the rename to sl / SHAPELOGIC_ (docs/CLEANUP-BT-NAMES.md), but those that stay (tests/check-names.sh)
check-names:
    bash tests/check-names.sh

# The names check, then clang-tidy over the project's own sources (needs LLVM: brew install llvm); with file names (a regex each, of the path), only those sources
check *files: check-names (build "dev")
    #!/usr/bin/env bash
    set -euo pipefail
    tidy=$(command -v run-clang-tidy || ls /opt/homebrew/opt/llvm/bin/run-clang-tidy 2>/dev/null || true)
    if [ -z "$tidy" ]; then echo "clang-tidy not found: install LLVM (brew install llvm / apt install clang-tidy)"; exit 1; fi
    # Homebrew's LLVM is not on the PATH: clang-tidy is beside run-clang-tidy
    bin=$(command -v clang-tidy || echo "$(dirname "$tidy")/clang-tidy")
    # On macOS the sources are read against the SDK the build's compiler
    # uses: Homebrew's clang may default to an older one, whose library
    # lacks what the build has (std::jthread)
    sdk=()
    if [ "$(uname)" = Darwin ]; then sdk=(-extra-arg=-isysroot "-extra-arg=$(xcrun --show-sdk-path)"); fi
    if [ -n "{{files}}" ]; then
      "$tidy" -quiet -clang-tidy-binary "$bin" "${sdk[@]}" -p build/dev {{files}}
    else
      "$tidy" -quiet -clang-tidy-binary "$bin" "${sdk[@]}" -p build/dev "$(pwd)/(core|engine|cli|python/src|tests/unit|tests/tools)/.*\.cpp$"
    fi

# ---- the web front end (web/, docs/PLAN_FINISHED/FRONTEND-PLAN.md; needs Node 22) ----

# Install the web front end's packages from its lockfile
app-install:
    cd web && npm ci

# Generate web/src/engine/api.generated.ts from api/*.json
app-gen:
    cd web && npm run gen

# Type check (node, renderer and e2e projects), lint and format check the web front end
app-check:
    cd web && npm run check

# The web front end's tests; the engine tests need `just build release` (or SHAPELOGIC_ENGINE)
app-test:
    cd web && npm test

# Run the app (electron-vite dev) with build/dev's engine, else build/release's, or SHAPELOGIC_ENGINE (clears ELECTRON_RUN_AS_NODE, which turns Electron into Node)
app-dev:
    cd web && env -u ELECTRON_RUN_AS_NODE npm run dev

# Run the app as app-dev does, with build/release's engine (built first): the optimized engine, for long solves
app-release: (build "release")
    cd web && env -u ELECTRON_RUN_AS_NODE SHAPELOGIC_ENGINE="{{justfile_directory()}}/build/release/engine/shapelogic_engine" npm run dev

# Build the app and run its end-to-end tests (Playwright's Electron driver; the release engine or SHAPELOGIC_ENGINE),
# side by side (E2E_WORKERS apps at once, half the cores by default); without arguments the timed test
# (perf.e2e.ts) follows, alone. The build is the run's own (web/out-e2e-<pid>, SHAPELOGIC_OUT_DIR), removed at the end.
app-e2e *args:
    #!/usr/bin/env bash
    set -euo pipefail
    cd web
    export SHAPELOGIC_OUT_DIR="out-e2e-$$"
    trap 'rm -rf "$SHAPELOGIC_OUT_DIR"' EXIT
    env -u ELECTRON_RUN_AS_NODE npm run e2e -- {{args}}
    {{ if args == "" { "env -u ELECTRON_RUN_AS_NODE npx playwright test --project=timed" } else { "" } }}

# Only the timed e2e test (perf.e2e.ts), alone, on a build of its own (as app-e2e)
app-e2e-timed:
    #!/usr/bin/env bash
    set -euo pipefail
    cd web
    export SHAPELOGIC_OUT_DIR="out-e2e-$$"
    trap 'rm -rf "$SHAPELOGIC_OUT_DIR"' EXIT
    env -u ELECTRON_RUN_AS_NODE npm run e2e-timed

# Package the app (electron-builder, web/tools/dist.ts) for this platform with the release engine: `--dir` the unpacked app only, `--arch x64` an Intel Mac's (after `just build release-x64`)
app-dist *args: (build "release")
    cd web && env -u ELECTRON_RUN_AS_NODE npm run dist -- {{args}}

# The packaged app's smoke test (after `just app-dist --dir`; SHAPELOGIC_PACKAGED_APP names another executable)
app-smoke:
    cd web && env -u ELECTRON_RUN_AS_NODE npx playwright test -c playwright.smoke.config.ts

# The older web-* names
alias web-install := app-install
alias web-gen := app-gen
alias web-check := app-check
alias web-test := app-test
alias web-dev := app-dev
alias web-e2e := app-e2e
alias web-dist := app-dist
alias web-smoke := app-smoke

# ---- the website and user guide (site/, site/README.md; needs Node 22.22+) ----

# Run the site with live reload on http://localhost:4321
site-dev:
    cd site && npm ci && npm run dev

# Build the site and check its links and the app's Help URLs
site-build:
    cd site && npm ci && npm run build && npm test

# Rebuild the site's demo of the app (site/public/demo/): the engine compiled to WebAssembly (needs Emscripten: brew install emscripten) under the renderer built for the browser; `--check` drives the result in Google Chrome
site-demo *args:
    emcmake cmake --preset wasm > /dev/null
    cmake --build --preset wasm
    cd web && npm run demo -- {{args}}

# Build the website's challenge page (site/public/challenge/play/, docs/PLAN_FINISHED/CHALLENGE-PLAN.md) and its manifest; `--test` adds the test challenge and writes web/out-challenge-test/ instead
challenge-build *args:
    cd web && npm run challenge -- {{args}}

# A challenge puzzle's look (docs/PLAN_FINISHED/CHALLENGE-PLAN.md, stage 11): from the user's puzzle file with its pictures, put in the git-ignored tmp/ (path from the repository's root), the web-sized pictures in site/public/challenge/puzzles/<name>/ and web/src/challenge/looks/<name>.json (web/tools/challenge-look.ts; refuses a file whose games are not the version's); `--check` checks every look's pictures against its manifest
challenge-look *args:
    cd web && npm run challenge-look -- {{args}}

# The /challenge/ pages' board pictures, taken in Google Chrome from the built play page (web/tools/challenge-goals.ts; just challenge-build first): each board's Show goal and its start, in site/public/challenge/puzzles/<name>/goals/ and starts/, listed in web/src/challenge/goals.json; [challenge…] takes only those again
challenge-goals *args:
    cd web && npm run challenge-goals -- {{args}}

# The challenge with live reload: the site on http://localhost:4321/challenge/ (its leaderboards; /challenge/leaderboard/?c=test-nested), the play page and its replays from their own dev server on :5180, behind the site (open http://localhost:4321/challenge/play/?c=heart8-b1, the test challenges too: ?c=test-push, ?c=test-nested; the addresses are printed once all three servers answer; it stops at once if a port is taken), and the API of `just challenge-api-dev` on :8787, so solves are recorded (`just challenge-seed` first for three on the test challenge's leaderboard)
challenge-dev:
    #!/usr/bin/env bash
    set -euo pipefail
    # the site passes /challenge/play/ to :5180, so a server moved to another port breaks the page
    for p in 4321 5180 8787; do
      if lsof -nP -iTCP:$p -sTCP:LISTEN -t >/dev/null 2>&1; then
        echo "port $p is in use (an earlier just challenge-dev?): $(lsof -nP -iTCP:$p -sTCP:LISTEN | awk 'NR==2 {print $1, "pid", $2}')" >&2
        exit 1
      fi
    done
    just challenge-api-dev & api=$!
    (cd web && npx vite -c challenge.vite.config.ts) & page=$!
    (
      until curl -s -o /dev/null http://localhost:4321/challenge/ && curl -s -o /dev/null http://localhost:5180/challenge/play/ && curl -s -o /dev/null http://localhost:8787/v1/health; do sleep 1; done
      printf '\n  Ready. Open the challenge through the site (not :5180, the play page'"'"'s own server):\n'
      printf '    http://localhost:4321/challenge/                    the cards and leaderboards\n'
      printf '    http://localhost:4321/challenge/play/?c=heart8-b1   a board (any challenge id after c=)\n'
      printf '    http://localhost:4321/challenge/play/?c=test-push   the test boards (also test-nested)\n\n'
    ) & ready=$!
    trap 'kill $api $page $ready 2>/dev/null || true' EXIT
    # --ignore-lock: in the foreground for an agent too (Astro would start itself in the background,
    # and the servers above would stop with this script)
    cd site && SL_CHALLENGE_DEV=1 npx astro dev --port 4321 --ignore-lock

# Three recorded solves of the test challenge put into the local API of `just challenge-api-dev` (web/tools/challenge-seed.ts; its D1 and R2 in site/challenge-api/.wrangler/), for its leaderboard and replays; run again, it puts the same three back
challenge-seed:
    cd site/challenge-api && npx wrangler d1 migrations apply shapelogic-challenge --local
    cd web && node tools/challenge-seed.ts

# The challenge page's specs (web/tests/challenge/, Google Chrome) over a --test build of their own, calling an API of their own (web/tools/challenge-api-server.ts: wrangler dev --local on :4792, its state in web/out-challenge-api/; just challenge-api-install first)
challenge-e2e *args:
    cd web && npx playwright test -c playwright.challenge.config.ts {{args}}

# The challenge API's packages (site/challenge-api: wrangler, workerd, Vitest; npm ci)
challenge-api-install:
    cd site/challenge-api && npm ci

# The challenge API's checks (types, ESLint, Prettier), then its tests inside workerd with a local D1 and R2 (site/challenge-api/test/); nothing reaches Cloudflare
challenge-api-test *args:
    cd site/challenge-api && npm run check && npx vitest run {{args}}

# The challenge API on http://localhost:8787, all local (D1 and R2 kept in site/challenge-api/.wrangler/; its variables from your .dev.vars, or from .dev.vars.example without one, which is never copied): curl -s localhost:8787/v1/health
challenge-api-dev *args:
    cd site/challenge-api && npx wrangler d1 migrations apply shapelogic-challenge --local && npx wrangler dev --local $([ -f .dev.vars ] || echo --env-file .dev.vars.example) {{args}}

# How much CPU the challenge API's work on the longest records takes, in workerd (the free plan gives a request 10 ms); [entries] [case] [--gzip]
challenge-api-cpu *args:
    cd site/challenge-api && npm run cpu -- {{args}}

# The live challenge API checked from outside after a deploy (site/challenge-api/scripts/smoke.ts): health, the leaderboards, CORS, refused records, a 413, no cookies; only requests it refuses, so nothing is stored; paced 1.5 s apart (about 25 s); `--api <origin>` for another API (a local `wrangler dev --local` with production's settings), `--pace <ms>`
challenge-smoke *args:
    cd site/challenge-api && node scripts/smoke.ts {{args}}

# A backup of the challenge's production data, taken before any change to it (site/challenge-api/README.md, "Backups"): the whole D1 as SQL and every solve's record from R2, in ../backups/production/database/shapelogic-challenge/<UTC time>[-label]/ beside the repo, kept for good; it only reads (as you are logged in to wrangler); [label: a-z, 0-9 and -]
challenge-backup *label:
    cd site/challenge-api && node scripts/backup.ts --out "{{justfile_directory()}}/../backups/production/database" {{label}}

# Hide a solve's name on the live leaderboard (the row then shows Anonymous, its replay stays); `--show` after the id brings it back. Runs against the Cloudflare account
challenge-hide id *show:
    cd site/challenge-api && node scripts/hide.ts {{id}} {{show}}

# The challenge's solves for research, in site/challenge-api/export/<challenge>/<puzzle>/ (solves.jsonl, summary.csv: site/challenge-api/README.md, "Research export"): the index from the live D1 (as you are logged in to wrangler), each record through the public API, a second run fetching only new solves; [challenge…]; `--local` reads `just challenge-api-dev`'s D1 and API instead (`--persist-to <state>`, `--api <origin>`, `--out <folder>`)
challenge-export *args:
    cd site/challenge-api && node scripts/export.ts {{args}}

# Retake the user guide's screenshots from the built app (site/src/assets/screens; after `just build release`)
docs-screenshots:
    #!/usr/bin/env bash
    set -euo pipefail
    cd web
    # a build of its own (SHAPELOGIC_OUT_DIR), as app-e2e's
    export SHAPELOGIC_OUT_DIR="out-docs-$$"
    trap 'rm -rf "$SHAPELOGIC_OUT_DIR"' EXIT
    env -u ELECTRON_RUN_AS_NODE npm run docs-shots

# ---- releases (the steps: `just release` with no version prints them) ----

# Start a release: with no version, how and the steps; with one (vX.Y), check, push the tag and make the draft release with release/notes/vX.Y.md
release version="":
    @bash .github/scripts/release.sh {{version}}

# Keep a copy of a release's files in release/vX.Y (git-ignored)
release-fetch version:
    mkdir -p release/{{version}}
    gh release download {{version}} -R shapelogicxyz/shapelogic -D release/{{version}} --clobber

# Remove all build directories
clean:
    rm -rf build
