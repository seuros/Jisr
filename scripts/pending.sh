# SPDX-License-Identifier: BSD-3-Clause
# Shared by the tools that stage a change. Only one may be pending.
# shellcheck shell=ash
dir=/tmp/jisr-pending

# Fails if there are staged changes, and also if uci cannot tell.
unstaged() {
	local staged
	staged=$(uci changes "$@")
	test -z "$staged"
}

# Hold the lock while working. A directory without an ID belongs to a helper
# that was killed before it had anything pending.
reserve() {
	exec 8> /tmp/jisr.lock
	flock -n 8
	test -e "$dir/id" || rm -rf "$dir"
	mkdir "$dir"
}
