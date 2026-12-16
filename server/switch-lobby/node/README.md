# 스위치 전용 로비 — 서버에 직접 올리기

Cloudflare Workers 대신 리눅스 서버에서 돌리는 방법이야. 로비 코드(`src/lobby.js`)는 같은 걸 쓰고,
`node/server.js`가 Workers 런타임이 해주던 일(HTTP·WebSocket 입구, 관리자 경로, 접속자 주소)을 대신해.

Cloudflare와 달리 요청마다 돈이 나가지 않으니까 중계에 하루 한도가 없어.

## 필요한 것

- Node 22 이상 (`node:sqlite`를 씀) — install.sh가 알아서 깔아
- Oracle Linux 9 / Rocky 9 / Ubuntu 22.04·24.04
- 열어둘 포트: 8790 (또는 앞에 TLS 프록시를 둘 거면 80·443)

## 올리기

    sudo useradd --system --home /opt/dqp-lobby --shell /usr/sbin/nologin dqp
    sudo mkdir -p /opt/dqp-lobby /var/lib/dqp-lobby
    sudo chown dqp:dqp /var/lib/dqp-lobby

    # Oracle Linux·Rocky·Ubuntu 다 돼
    sudo git clone --depth 1 https://github.com/hyunwoo597-boop/Dragons-crawn-Pro-NX-.git /opt/dqp-lobby

    # 관리자 비밀번호 (16자 이상)
    printf 'DQP_ADMIN_TOKEN=%s\n' "$(openssl rand -hex 24)" | sudo tee /etc/dqp-lobby.env
    sudo chmod 600 /etc/dqp-lobby.env

    sudo cp /opt/dqp-lobby/server/switch-lobby/node/dqp-lobby.service /etc/systemd/system/
    sudo systemctl daemon-reload
    sudo systemctl enable --now dqp-lobby

확인:

    curl -s http://127.0.0.1:8790/
    # {"service":"dqp-nx-lobby","proto":1,"switch_only":true,"sockets":0}

## 클라이언트가 붙는 주소

포팅의 `src/net/online_config.h`에 있는 `kSwitchLobbyUrl`을 바꾸고 다시 빌드해야 해.

- 인증서 없이: `ws://<주소>:8790`
- TLS 프록시를 앞에 두면: `wss://<도메인>`

## 앞에 TLS 프록시를 둘 때

Caddy 한 줄이면 인증서까지 알아서 받아와:

    lobby.example.com {
        reverse_proxy 127.0.0.1:8790
    }

이 경우 `server.js`에 `--trust-proxy`를 붙여야 접속자 주소가 프록시 것이 아니라 진짜 주소로 잡혀.

## 관리자 페이지

`http://<주소>:8790/admin` — 한국어. 영어판은 `/admin/full`.
비밀번호는 `/etc/dqp-lobby.env`의 `DQP_ADMIN_TOKEN`이야.

## 옵션

    --host                 기본 0.0.0.0
    --port                 기본 8790
    --db                   기본 :memory: — 서비스 파일은 /var/lib/dqp-lobby/lobby.db 를 씀
    --admin-token          DQP_ADMIN_TOKEN 환경변수로 줘도 돼
    --trust-proxy          앞에 프록시가 있을 때
    --relay-daily-frames   하루 중계 프레임 한도. 0이면 무제한 (서버에서는 0)
