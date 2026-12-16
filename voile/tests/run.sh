#!/bin/bash
# Runs the tests of voile-wine's own additions.
#
# Those that need no Wine always run: each is a program of the host that
# includes the code it tests.
#
# The others are Windows programs, which run when WINE names the wine of a
# runtime built from these sources (Voile's build/stage/bin/wine) and
# x86_64-w64-mingw32-clang is on the PATH (Voile's build/toolchain/llvm-mingw).
# They use the prefix of WINEPREFIX. xgameruntime-sign-in.c is not among them:
# it signs an account in to Xbox, and is run by hand. event-pool-replies tests
# the event pool only where there is one, with ntsync: when WINE runs the
# program on the Linux engine.
#
# PIPE_BUDGET=1 also runs pipe-budget, and event-pool-replies under it: it
# holds the pipes of the whole Mac, other programs' too, to 512 bytes meanwhile.
set -euo pipefail
tests="$(cd "$(dirname "$0")" && pwd)"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT

host_cc=(cc -std=gnu11 -O1 -g -Wall -Wextra -Werror)
for test in xbox-host-wire sealed-files; do
    "${host_cc[@]}" -pthread -o "$work/$test" "$tests/$test.c"
    "$work/$test"
done

if [[ "$(uname)" == Darwin ]]; then
    "${host_cc[@]}" -Wno-unused-parameter -Wno-deprecated-declarations -o "$work/cursor-clipping" \
        "$tests/cursor-clipping.m" -framework AppKit -framework ApplicationServices
    "$work/cursor-clipping"
fi

# The replies a thread may leave unread fit a macOS pipe that cannot grow.
pipe_budget=
if [[ "${PIPE_BUDGET:-}" == 1 && "$(uname)" == Darwin ]]; then
    "${host_cc[@]}" -o "$work/pipe-budget" "$tests/pipe-budget.c"
    replies="$(sed -n 's/^#define MAX_UNREAD_REPLIES \([0-9]*\)$/\1/p' "$tests/../../dlls/ntdll/unix/unix_private.h")"
    "$work/pipe-budget" --replies "$replies"
    pipe_budget="$work/pipe-budget"
fi

if [[ -z "${WINE:-}" ]]; then
    echo "WINE is not set: the Windows tests did not run"
    exit 0
fi
mingw=(x86_64-w64-mingw32-clang -O1 -g -Wall -Wextra -Werror)
export WINEDEBUG="${WINEDEBUG:--all}"

"${mingw[@]}" -o "$work/xgameruntime-threading.exe" "$tests/xgameruntime-threading.c"
"$WINE" "$work/xgameruntime-threading.exe"

"${mingw[@]}" -o "$work/event-pool-replies.exe" "$tests/event-pool-replies.c"
${pipe_budget:+"$pipe_budget"} "$WINE" "$work/event-pool-replies.exe"

# A game whose program and library are sealed: their plaintext in one folder,
# and in the installation the same files made unreadable, a page at a time.
mkdir "$work/game" "$work/unsealed"
"${mingw[@]}" -o "$work/unsealed/sealed-game.exe" "$tests/sealed-game.c"
"${mingw[@]}" -shared -DSEALED_LIBRARY -o "$work/unsealed/sealed-game-library.dll" "$tests/sealed-game.c"
for file in sealed-game.exe sealed-game-library.dll; do
    # What matters is that it is not the program any more, and ends on a page.
    LC_ALL=C tr '\000-\377' '\245-\377\000-\244' < "$work/unsealed/$file" > "$work/game/$file"
    size="$(stat -f %z "$work/game/$file" 2>/dev/null || stat -c %s "$work/game/$file")"
    head -c $(( (4096 - size % 4096) % 4096 )) /dev/zero >> "$work/game/$file"
done
WINE_OBELISK_SEALED="$work/game" WINE_OBELISK_UNSEALED="$work/unsealed" "$WINE" "$work/game/sealed-game.exe"
# Without its plaintext, a sealed program is no program at all.
if "$WINE" "$work/game/sealed-game.exe" >/dev/null 2>&1; then
    echo "a sealed program ran without its plaintext" >&2
    exit 1
fi
