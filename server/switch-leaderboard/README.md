# DQP-NX Switch-only leaderboards beta

Separate from the existing multiplayer server. This is a voluntary, UNVERIFIED local best-time sharing board, not a clean competitive ranking. Publications include timed boss and Fight All clears, the largest number of distinct bosses beaten by one local character, total individual boss wins across local characters, and player one's unlocked trophy count. Count boards rank higher totals first. No character names, save files, lobby secrets or game files are sent. X twice and enter a public alias to upload; Y twice removes all public scores. A refresh; B closes; D-pad left/right changes board. No submission occurs on game start or menu open. Unknown/incomplete times are omitted. The server uses an independent account secret kept under leaderboard/online_identity.ini. Account auth is not device attestation. PC clients could emulate the protocol. Do not market this as verified competitive play.

## Deployment

From this directory, run node --test validation.test.js then npx wrangler deploy using YOUR OWN Cloudflare account (no existing lobby account needed). The DQP-NX client now ships with the verified dedicated endpoint `wss://dqp-nx-leaderboard-beta.hyunwookim-823.workers.dev/leaderboard`. No nx.ini setup is required; any former LEADERBOARD_URL override is intentionally ignored to keep the independent ranking identity scoped to the approved host. No server is deployed by a normal game build. The Worker was separately deployed and its health and read-only WebSocket query passed. This uses WSS and existing certificate validation. /health provides the protocol version. Do not copy the existing multiplayer identity to the leaderboard directory. Test with separate Switch accounts before public release.

## Remaining work

Verified timing, cheat/integrity checks, solo/co-op separation, battle event capture, additional campaign save statistics, friends/weekly/monthly ranking and real-device testing. The Asia 1.02 stage-end hook is not confirmed in the supplied PC docs. Separate deployment and rate/abuse review required. The validation test covers payload rules only, not Cloudflare integration or Switch behavior.

## GitHub Actions deployment (dedicated account)

Use the private repository's Actions secrets `DQP_NX_CF_API_TOKEN` (account-scoped Workers Editor API token) and `DQP_NX_CF_ACCOUNT_ID` (account ID). Never paste either secret in chat, commit it, or reuse another operator's multiplayer credentials. Enable the account's workers.dev subdomain if prompted. The workflow `Deploy independent Switch leaderboard beta` validates the code, deploys only `dqp-nx-leaderboard-beta`, and tests /health and a read-only WebSocket list request. The job summary exposes the public WSS endpoint, not credentials. A new explicitly approved workflow-file commit can trigger deployment after credentials are configured. Normal Switch builds and game update publishing are not triggers for this workflow. No game build, multiplayer server or update repo is modified by this job.

## 관리자 페이지

/ admin (공백 없이 `/admin`)에서 접속. Cloudflare Dashboard > Workers & Pages > dqp-nx-leaderboard-beta > Settings > Variables and Secrets에서 Secret 타입의 LEADERBOARD_ADMIN_TOKEN (32자 이상, 충분히 무작위인 값)을 설정한다. 절대 코드, 로그, URL에 넣지 않는다. 미설정 시 관리자 API는 503으로 거부된다. 브라우저에서는 토큰을 메모리에만 보관한다. 기록별 삭제, 사용자 기록 삭제, 차단 및 해제, 개별/전체 순위 초기화, 기록 및 차단 목록 JSON 내보내기를 지원한다. 백업에 인증 해시와 IP는 포함하지 않으며 전체 DB 복원 기능은 아니다. 삭제는 재등록을 막지 않으며 계정 차단은 해당 계정 ID에만 적용된다. Cloudflare 실제 과금 통계는 Dashboard에서 확인한다. 기존 게임 프로토콜과 10위 저장 제한을 유지한다.
