#!/usr/bin/env bash
# PS4NX: puts the Switch-only lobby on a fresh Ubuntu machine and keeps it running. Written for Oracle Cloud's
# Always Free Ubuntu 24.04 image, which ships Node 18 and blocks every port but SSH.
#
#   sudo bash install.sh
#
# Run it again any time to update: it pulls the newest code and restarts the service, keeping the database and token.
set -euo pipefail

REPO=${REPO:-https://github.com/hyunwoo597-boop/Dragons-crawn-Pro-NX-.git}
DIR=/opt/dqp-lobby
DATA=/var/lib/dqp-lobby
ENVFILE=/etc/dqp-lobby.env
PORT=${PORT:-8790}

[[ $EUID -eq 0 ]] || { echo "sudo로 실행해줘: sudo bash install.sh"; exit 1; }

echo "== 1/6 필요한 것 설치"
export DEBIAN_FRONTEND=noninteractive
apt-get update -qq
apt-get install -y -qq curl git ca-certificates iptables-persistent >/dev/null

# node:sqlite needs 22; Ubuntu 24.04 ships 18.
if ! node --version 2>/dev/null | grep -qE '^v(2[2-9]|[3-9][0-9])'; then
  echo "== Node 22 설치"
  curl -fsSL https://deb.nodesource.com/setup_22.x | bash - >/dev/null
  apt-get install -y -qq nodejs >/dev/null
fi
node --version

echo "== 2/6 계정과 폴더"
id dqp &>/dev/null || useradd --system --home "$DIR" --shell /usr/sbin/nologin dqp
mkdir -p "$DATA"
chown dqp:dqp "$DATA"

echo "== 3/6 코드 받기"
if [[ -d $DIR/.git ]]; then git -C "$DIR" fetch -q --depth 1 origin main && git -C "$DIR" reset -q --hard FETCH_HEAD
else git clone -q --depth 1 "$REPO" "$DIR"; fi

echo "== 4/6 관리자 비밀번호"
if [[ ! -f $ENVFILE ]]; then
  printf 'DQP_ADMIN_TOKEN=%s\n' "$(head -c 24 /dev/urandom | od -An -tx1 | tr -d ' \n')" > "$ENVFILE"
  chmod 600 "$ENVFILE"
fi

echo "== 5/6 포트 $PORT 열기"
# Oracle's Ubuntu image rejects everything after the SSH rule, so this goes in front of that REJECT.
if ! iptables -C INPUT -p tcp --dport "$PORT" -j ACCEPT 2>/dev/null; then
  iptables -I INPUT 6 -p tcp --dport "$PORT" -j ACCEPT
  netfilter-persistent save >/dev/null
fi

echo "== 6/6 서비스 등록"
sed "s|--port 8790|--port $PORT|" "$DIR/server/switch-lobby/node/dqp-lobby.service" > /etc/systemd/system/dqp-lobby.service
systemctl daemon-reload
systemctl enable -q --now dqp-lobby
systemctl restart dqp-lobby
sleep 2

echo
if systemctl is-active --quiet dqp-lobby; then
  echo "로비가 돌아가고 있어."
else
  echo "서비스가 안 떴어. 로그: journalctl -u dqp-lobby -n 40 --no-pager"; exit 1
fi
curl -s "http://127.0.0.1:$PORT/" || true
echo
IP=$(curl -s --max-time 5 https://api.ipify.org || echo '<공인 IP>')
echo "접속 주소 : ws://$IP:$PORT"
echo "관리자    : http://$IP:$PORT/admin"
echo "비밀번호  : $(grep -o '[0-9a-f]\{48\}' "$ENVFILE")"
echo
echo "오라클 콘솔에서 보안 목록에 TCP $PORT 인그레스 규칙도 넣어야 밖에서 붙어."
