#!/bin/sh

# Write important userspace diagnostics to the kernel ring buffer (which
# klogd forwards to syslogd) to avoid duplicate logread entries.
if [ "$#" -gt 0 ]; then
	msg="$*"
	wrote_kmsg=0
	if [ -c /dev/kmsg ]; then
		if printf '<4>wap610n: %s\n' "$msg" > /dev/kmsg 2>/dev/null; then
			wrote_kmsg=1
		fi
	fi
	if [ "$wrote_kmsg" = "0" ] || ! pidof klogd >/dev/null 2>&1; then
		if [ -S /dev/log ]; then
			logger -t wap610n "$msg" >/dev/null 2>&1 || true
		fi
	fi
fi
