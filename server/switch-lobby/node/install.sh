#!/usr/bin/env bash
# PS4NX: puts the Switch-only lobby on a fresh machine and keeps it running. Written for Oracle Cloud's Always Free
# images — Oracle Linux and Rocky (dnf, firewalld) as well as Ubuntu (apt, iptables) — none of which ship a new enough
# Node, and all of which let nothing but SSH through until told otherwise.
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

if command -v apt-get >/dev/null; then PKG=apt; elif command -v dnf >/dev/null; then PKG=dnf; else
  echo "apt도 dnf도 없는 배포판이야. 수동 설치가 필요해."; exit 1; fi
echo "== 1/6 필요한 것 설치 ($PKG)"
if [[ $PKG == apt ]]; then
  export DEBIAN_FRONTEND=noninteractive
  apt-get update -qq
  apt-get install -y -qq curl git ca-certificates iptables-persistent >/dev/null
else
  dnf install -y -q curl git ca-certificates >/dev/null
fi

# node:sqlite needs 22, and no image ships one.
if ! node --version 2>/dev/null | grep -qE '^v(2[2-9]|[3-9][0-9])'; then
  echo "== Node 22 설치"
  if [[ $PKG == apt ]]; then
    curl -fsSL https://deb.nodesource.com/setup_22.x | bash - >/dev/null
    apt-get install -y -qq nodejs >/dev/null
  else
    curl -fsSL https://rpm.nodesource.com/setup_22.x | bash - >/dev/null
    dnf install -y -q nodejs >/dev/null
  fi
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
# The images reject everything after the SSH rule, so this has to go in front of that REJECT.
if systemctl is-active --quiet firewalld 2>/dev/null; then
  firewall-cmd -q --permanent --add-port="$PORT/tcp"
  firewall-cmd -q --reload
elif ! iptables -C INPUT -p tcp --dport "$PORT" -j ACCEPT 2>/dev/null; then
  iptables -I INPUT 6 -p tcp --dport "$PORT" -j ACCEPT
  command -v netfilter-persistent >/dev/null && netfilter-persistent save >/dev/null || true
  command -v iptables-save >/dev/null && iptables-save > /etc/iptables/rules.v4 2>/dev/null || true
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
