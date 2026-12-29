#!/bin/sh
# Auto-reconnecting ssh-j.com reverse SSH tunnel watchdog for WAP610N

WATCHDOG_PID_FILE="/tmp/sshj_tunnel.pid"
SSH_PID_FILE="/tmp/sshj_ssh.pid"
LOG_FILE="/tmp/sshj_tunnel.log"
LOCK_DIR="/tmp/sshj_tunnel.lock"
KNOWN_HOSTS_PERSIST="/mnt/jffs2/dropbear/known_hosts"
[ -r /lib/wap610n_conf.sh ] && . /lib/wap610n_conf.sh

get_conf_val() {
	wap_sysconf_get "$1" ""
}

is_valid_ident() {
	case "$1" in
		""|*[!A-Za-z0-9_-]*)
			return 1
			;;
		*)
			return 0
			;;
	esac
}

is_valid_server() {
	case "$1" in
		""|*[!A-Za-z0-9.-]*)
			return 1
			;;
		*)
			return 0
			;;
	esac
}

is_valid_port() {
	case "$1" in
		""|*[!0-9]*)
			return 1
			;;
		*)
			[ "$1" -ge 1 ] && [ "$1" -le 65535 ] 2>/dev/null
			;;
	esac
}

read_cfg() {
	SSHJ_EN=$(get_conf_val "SSHJ_Enabled")
	[ -z "$SSHJ_EN" ] && SSHJ_EN=0
	SSHJ_USER=$(get_conf_val "SSHJ_User")
	SSHJ_HOST=$(get_conf_val "SSHJ_Host")
	[ -z "$SSHJ_HOST" ] && SSHJ_HOST="wap610n"
	SSHJ_SERVER=$(get_conf_val "SSHJ_Server")
	[ -z "$SSHJ_SERVER" ] && SSHJ_SERVER="ssh-j.com"
	SSHJ_PORT=$(get_conf_val "SSHJ_Port")
	[ -z "$SSHJ_PORT" ] && SSHJ_PORT="22"
}

is_alive() {
	pf="$1"
	if [ -f "$pf" ]; then
		pid=$(cat "$pf" 2>/dev/null)
		case "$pid" in
			""|*[!0-9]*)
				return 1
				;;
			*)
				kill -0 "$pid" 2>/dev/null && return 0
				;;
		esac
	fi
	return 1
}

is_ssh_established() {
	awk 'NR>1 && $4 == "01" && $3 ~ /:0016$/ { found=1; exit } END { exit !found }' /proc/net/tcp 2>/dev/null
}

kill_pidfile() {
	pf="$1"
	if [ -f "$pf" ]; then
		pid=$(cat "$pf" 2>/dev/null)
		case "$pid" in
			""|*[!0-9]*)
				;;
			*)
				kill "$pid" 2>/dev/null || true
				_wi=0
				while [ "$_wi" -lt 10 ] && kill -0 "$pid" 2>/dev/null; do
					usleep 100000 2>/dev/null || sleep 1
					_wi=$((_wi + 1))
				done
				kill -0 "$pid" 2>/dev/null && kill -9 "$pid" 2>/dev/null || true
				;;
		esac
		rm -f "$pf" 2>/dev/null || true
	fi
}

release_lock() {
	rm -f "$LOCK_DIR" 2>/dev/null || true
}

acquire_lock() {
	tries=0
	while ! ln -s "$$" "$LOCK_DIR" 2>/dev/null; do
		lpid=$(readlink "$LOCK_DIR" 2>/dev/null)
		case "$lpid" in
			""|*[!0-9]*)
				rm -rf "$LOCK_DIR" 2>/dev/null || true
				continue
				;;
			*)
				if ! kill -0 "$lpid" 2>/dev/null; then
					rm -f "$LOCK_DIR" 2>/dev/null || true
					continue
				fi
				;;
		esac
		tries=$((tries + 1))
		[ "$tries" -ge 10 ] && return 1
		sleep 1
	done
	trap 'release_lock' 0
	trap 'release_lock; exit 130' 1 2 15
	return 0
}

do_stop() {
	kill_pidfile "$WATCHDOG_PID_FILE"
	kill_pidfile "$SSH_PID_FILE"
}

do_run() {
	read_cfg
	if [ "$SSHJ_EN" != "1" ] || ! is_valid_ident "$SSHJ_USER" || ! is_valid_ident "$SSHJ_HOST"; then
		exit 0
	fi
	if ! is_valid_server "$SSHJ_SERVER" || ! is_valid_port "$SSHJ_PORT"; then
		exit 0
	fi
	[ -x /usr/bin/ssh ] || exit 0

	export HOME=/root
	mkdir -p /root/.ssh 2>/dev/null || true
	chmod 700 /root /root/.ssh 2>/dev/null || true
	if [ -f "$KNOWN_HOSTS_PERSIST" ] && [ ! -f /root/.ssh/known_hosts ]; then
		cp -f "$KNOWN_HOSTS_PERSIST" /root/.ssh/known_hosts 2>/dev/null || true
		chmod 600 /root/.ssh/known_hosts 2>/dev/null || true
	fi

	echo "$$" > "$WATCHDOG_PID_FILE"
	SSH_PID=""
	SLEEP_PID=""
	cleanup_run() {
		trap - 0 1 2 15
		[ -n "$SLEEP_PID" ] && kill "$SLEEP_PID" 2>/dev/null || true
		[ -n "$SSH_PID" ] && kill "$SSH_PID" 2>/dev/null || true
		rm -f "$SSH_PID_FILE" 2>/dev/null || true
		if [ "$(cat "$WATCHDOG_PID_FILE" 2>/dev/null)" = "$$" ]; then
			rm -f "$WATCHDOG_PID_FILE" 2>/dev/null || true
		fi
		exit 0
	}
	trap 'cleanup_run' 0 1 2 15

	while true; do
		read_cfg
		if [ "$SSHJ_EN" != "1" ] || ! is_valid_ident "$SSHJ_USER" || ! is_valid_ident "$SSHJ_HOST" || \
		   ! is_valid_server "$SSHJ_SERVER" || ! is_valid_port "$SSHJ_PORT"; then
			break
		fi
		# Cap log size on 8MB tmpfs
		if [ -f "$LOG_FILE" ]; then
			_lsz=$(wc -c < "$LOG_FILE" 2>/dev/null | tr -d ' \t\r\n')
			case "$_lsz" in ''|*[!0-9]*) ;; *) [ "$_lsz" -gt 16384 ] && : > "$LOG_FILE" ;; esac
		fi
		SSH_OPT=""
		if ! grep -q "^${SSHJ_SERVER} " /root/.ssh/known_hosts 2>/dev/null; then
			SSH_OPT="-y"
		fi
		/usr/bin/ssh $SSH_OPT -N -K 30 -I 0 -o ExitOnForwardFailure=yes \
			-R "${SSHJ_HOST}:${SSHJ_PORT}:127.0.0.1:22" \
			"${SSHJ_USER}@${SSHJ_SERVER}" </dev/null >"$LOG_FILE" 2>&1 &
		SSH_PID=$!
		echo "$SSH_PID" > "$SSH_PID_FILE"
		# Persist newly learned TOFU host key so subsequent reboots drop blind -y
		if [ "$SSH_OPT" = "-y" ]; then
			(
				sleep 10
				if grep -qF "${SSHJ_SERVER} " /root/.ssh/known_hosts 2>/dev/null && \
				   ! cmp -s /root/.ssh/known_hosts "$KNOWN_HOSTS_PERSIST" 2>/dev/null; then
					if [ -x /bin/config_lock.sh ] && /bin/config_lock.sh $$ >/dev/null 2>&1; then
						mkdir -p /mnt/jffs2/dropbear 2>/dev/null || true
						cp -f /root/.ssh/known_hosts "$KNOWN_HOSTS_PERSIST" 2>/dev/null || true
						chmod 600 "$KNOWN_HOSTS_PERSIST" 2>/dev/null || true
						/bin/config_unlock.sh $$ >/dev/null 2>&1 || true
						[ -x /bin/config_save.sh ] && /bin/config_save.sh </dev/null >/dev/null 2>&1 &
					fi
				fi
			) </dev/null >/dev/null 2>&1 &
		fi
		wait "$SSH_PID" 2>/dev/null || true
		SSH_PID=""
		rm -f "$SSH_PID_FILE" 2>/dev/null || true
		sleep 15 &
		SLEEP_PID=$!
		wait "$SLEEP_PID" 2>/dev/null || true
		SLEEP_PID=""
	done
}

do_start() {
	read_cfg
	[ "$SSHJ_EN" = "1" ] || exit 0
	is_valid_ident "$SSHJ_USER" || exit 0
	is_valid_ident "$SSHJ_HOST" || exit 0
	is_valid_server "$SSHJ_SERVER" || exit 0
	is_valid_port "$SSHJ_PORT" || exit 0
	[ -x /usr/bin/ssh ] || exit 0

	if is_alive "$WATCHDOG_PID_FILE"; then
		exit 0
	fi

	/bin/sshj_tunnel.sh _run </dev/null >/dev/null 2>&1 &
}

case "$1" in
	start)
		acquire_lock || exit 1
		do_start
		;;
	stop)
		acquire_lock || exit 1
		do_stop
		;;
	restart)
		acquire_lock || exit 1
		do_stop
		sleep 1
		do_start
		;;
	status)
		if is_alive "$SSH_PID_FILE" && is_ssh_established; then
			echo "running"
			exit 0
		elif is_alive "$SSH_PID_FILE" || is_alive "$WATCHDOG_PID_FILE"; then
			echo "connecting"
			exit 0
		else
			echo "stopped"
			exit 1
		fi
		;;
	_run)
		do_run
		;;
	*)
		echo "Usage: $0 {start|stop|restart|status}"
		exit 1
		;;
esac
