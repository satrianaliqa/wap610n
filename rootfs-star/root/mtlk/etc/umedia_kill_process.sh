#!/bin/sh

TARGET="$1"
if [ -z "$TARGET" ]; then
	logger -t umedia_kill "no process name supplied" 2>/dev/null || true
	exit 1
fi

attempt=0
while [ $attempt -lt 10 ]; do
	# Skip self and zombie ('Z') processes which cannot be killed by SIGKILL
	A=`ps | grep -F "$TARGET" | grep -v grep | grep -v umedia_kill_process.sh | awk -v self=$$ '$1 != self && $3 !~ /^Z/ && $4 !~ /^Z/ {print $1}'`
	if [ -z "$A" ]; then
		exit 0
	fi
	for a in $A
	do
		kill -9 "$a" 2>/dev/null || true
	done
	attempt=`expr $attempt + 1`
	sleep 1
done

logger -t umedia_kill "timed out killing $TARGET" 2>/dev/null || true
exit 1
