#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2014-2026 James Dooley (aka formuls)

# brand-osc.sh <open-stage-control-dir> <version>
#
# Rebrands the Open Stage Control client in two places.
#
# The greeting header, which ships as:
#
#     Open Stage Control <span class="version">v1.31.0</span>
#
# and becomes:
#
#     formuls <span class="version">0.3.0-beta</span>
#
# And the browser tab, which would read "Open Stage Control v1.31.0
# (_main.json)" and becomes "formuls v0.3.0-beta". Three places set it: a page
# has no <title> until the client has loaded, index.js then sets the default
# one, and the server's setTitle event appends the session's file name.
#
# The build scripts call this straight after unpacking the downloaded
# Open Stage Control package, so the shipped GUI carries formuls' own name
# and version rather than the toolkit's.
#
# Deliberately matched on the text rather than on a line number: the header
# is at line 40 in 1.31.0, but that will move the moment Open Stage Control
# is updated, and a rebrand that silently does nothing is worse than one
# that stops the build. If the markup ever changes, this fails loudly with
# the line it actually found.
#
# POSIX sh, and it avoids `sed -i` because BSD and GNU sed disagree about
# that flag -- so it works unchanged on macOS and Linux.

set -e

OSC_DIR="$1"
VERSION="$2"

if [ -z "$OSC_DIR" ] || [ -z "$VERSION" ]; then
    echo "usage: brand-osc.sh <open-stage-control-dir> <version>" >&2
    exit 1
fi

INDEX="$OSC_DIR/client/index.html"

if [ ! -f "$INDEX" ]; then
    echo "ERROR: no such file: $INDEX" >&2
    echo "       (expected the client folder of an Open Stage Control package)" >&2
    exit 1
fi

# rebrand <file> <text already there once branded> <sed -E program> <what it is>
#
# Does nothing if the file is already branded (a rebuild over an existing
# tree), and stops the build if the edit did not produce the branded text.
rebrand() {
    if grep -qF -- "$2" "$1"; then
        echo "$4: already branded; leaving it alone"
        return 0
    fi
    sed -E "$3" "$1" > "$1.branding.tmp"
    if ! grep -qF -- "$2" "$1.branding.tmp"; then
        rm -f "$1.branding.tmp"
        echo "ERROR: could not rebrand the $4 in:" >&2
        echo "       $1" >&2
        echo "       Open Stage Control must have changed. Find the new form of" >&2
        echo "       the text and update brand-osc.sh to match." >&2
        exit 1
    fi
    mv "$1.branding.tmp" "$1"
    echo "$4: branded as formuls $VERSION"
}

# A minified JavaScript identifier: the names change with every o-s-c release.
ID='[A-Za-z_$][A-Za-z0-9_$]*'

rebrand "$INDEX" "formuls <span class=\"version\">$VERSION</span>" \
    's|Open Stage Control <span class="version">[^<]*</span>|formuls <span class="version">'"$VERSION"'</span>|' \
    "greeting header"

rebrand "$INDEX" "<title>formuls v$VERSION</title>" \
    's|<meta charset="utf-8"/>|&<title>formuls v'"$VERSION"'</title>|' \
    "page title"

rebrand "$OSC_DIR/client/index.js" "title||\"formuls v$VERSION\"" \
    's/title\|\|'"$ID"'\.productName\+" v"\+'"$ID"'\.version/title||"formuls v'"$VERSION"'"/' \
    "tab title"

# setTitle:function(e){n.title||(document.title=o+(e?" ("+e+")":""))}
rebrand "$OSC_DIR/client/callbacks.js" "/*formuls title*/" \
    's/\(document\.title=('"$ID"')\+\('"$ID"'\?" \("\+'"$ID"'\+"\)":""\)\)/(document.title=\1\/*formuls title*\/)/' \
    "tab title without the session file name"
