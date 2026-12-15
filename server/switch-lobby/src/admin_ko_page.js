// PS4NX: the Korean admin page of the Switch-only lobby, served at /admin. It is what Luka uses from a phone:
// how many players are on right now, and the block list for players reported for cheating. The PC port's full
// English dashboard stays at /admin/full. Same token, same API, no inline script or style (strict CSP).
export const ADMIN_KO_HTML = String.raw`<!doctype html>
<html lang="ko">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<meta name="referrer" content="no-referrer">
<meta name="robots" content="noindex, nofollow">
<title>DQP-NX 스위치 서버 관리</title>
<link rel="stylesheet" href="/admin/ko.css">
</head>
<body>
<header>
  <h1>DQP-NX 스위치 서버 관리</h1>
  <p class="muted">스위치 전용 로비입니다. 접속 현황을 보고, 신고받은 사람을 차단합니다.</p>
</header>
<main>
  <form id="login" class="panel" autocomplete="off">
    <label for="token">관리자 비밀번호</label>
    <input id="token" type="password" autocomplete="off" spellcheck="false" required>
    <label class="check"><input id="remember" type="checkbox"> 이 탭에서 기억하기</label>
    <button type="submit">들어가기</button>
    <p id="login-error" class="error" role="alert"></p>
  </form>

  <section id="dash" hidden>
    <div class="panel">
      <div class="head">
        <h2>지금 접속</h2>
        <button id="refresh" type="button" class="quiet">새로고침</button>
        <button id="signout" type="button" class="quiet">나가기</button>
      </div>
      <div class="cards">
        <div class="card"><span class="label">접속 중</span><strong id="c-online">-</strong></div>
        <div class="card"><span class="label">방에 있음</span><strong id="c-in-rooms">-</strong></div>
        <div class="card"><span class="label">열린 방</span><strong id="c-rooms">-</strong></div>
        <div class="card"><span class="label">오늘 접속</span><strong id="c-sessions">-</strong></div>
        <div class="card"><span class="label">오늘 만든 방</span><strong id="c-rooms-today">-</strong></div>
        <div class="card"><span class="label">오늘 최다 동시 접속</span><strong id="c-peak">-</strong></div>
      </div>
      <p id="live-note" class="muted" role="status"></p>
    </div>

    <div class="panel">
      <h2>접속자</h2>
      <p class="muted">지금 이 서버에 붙어 있는 사람입니다. 어디에도 저장하지 않고 그때그때 읽어서 보여 줍니다. 신고받은 사람을 찾으면 그 줄의 차단 버튼을 누르세요. 주소는 신고 처리에만 쓰고 남에게 알려 주지 마세요.</p>
      <div id="online-list"></div>
    </div>

    <div class="panel">
      <h2>차단 목록</h2>
      <p class="muted">신고받은 사람을 못 들어오게 막습니다. 게임에서 보이는 온라인 이름을 적거나, 숫자만 적으면 계정 번호로 막습니다. 이름으로 막으면 그 이름을 쓰는 사람은 계정을 새로 만들어도 막히고, 계정 번호로 막으면 이름을 바꿔도 막힙니다. 식별 파일을 지우고 이름까지 바꾸면 새 사람으로 들어올 수 있어서, 완전한 차단은 아닙니다.</p>
      <div class="form">
        <label for="ban-target">이름 또는 계정 번호</label>
        <input id="ban-target" type="text" maxlength="64" autocomplete="off" spellcheck="false" placeholder="NX_Someone">
        <label for="ban-reason">사유</label>
        <input id="ban-reason" type="text" maxlength="200" autocomplete="off" placeholder="치트 사용 신고">
        <button id="ban-add" type="button">차단하기</button>
      </div>
      <p id="ban-note" class="muted" role="status"></p>
      <div id="ban-list"></div>
    </div>

    <p class="muted foot">자세한 통계는 <a href="/admin/full">영문 대시보드</a>에 있습니다.</p>
  </section>
</main>
<script src="/admin/ko.js"></script>
</body>
</html>`;

export const ADMIN_KO_CSS = String.raw`:root { color-scheme: dark; }
* { box-sizing: border-box; }
body { margin: 0; padding: 0 0 32px; background: #14121a; color: #ece6da;
  font: 15px/1.6 system-ui, -apple-system, "Segoe UI", Roboto, "Noto Sans KR", sans-serif; }
header { padding: 20px 16px 8px; }
h1 { margin: 0; font-size: 19px; color: #f0ce78; }
h2 { margin: 0; font-size: 16px; color: #f0ce78; }
main { padding: 0 16px; display: grid; gap: 16px; max-width: 760px; }
.muted { color: #a79c8c; font-size: 13px; margin: 6px 0; }
.error { color: #ff6058; min-height: 18px; margin: 6px 0 0; }
.panel { background: #1d1a26; border: 1px solid #332c44; border-radius: 12px; padding: 16px; display: grid; gap: 10px; }
.head { display: flex; align-items: center; gap: 8px; flex-wrap: wrap; }
.head h2 { flex: 1 1 auto; }
label { font-size: 13px; color: #cfc4b2; }
.check { display: flex; align-items: center; gap: 8px; }
input[type=text], input[type=password] { width: 100%; padding: 10px 12px; border-radius: 8px;
  border: 1px solid #4a3f5e; background: #120f18; color: #ece6da; font: inherit; }
button { padding: 10px 14px; border-radius: 8px; border: 1px solid #6b5a2e; background: #f0ce78; color: #241c0c;
  font: inherit; font-weight: 600; cursor: pointer; }
button.quiet { background: transparent; color: #cfc4b2; border-color: #4a3f5e; font-weight: 400; }
button.danger { background: transparent; color: #ff8a84; border-color: #70353a; font-weight: 400; padding: 6px 10px; }
button[disabled] { opacity: .5; cursor: default; }
.cards { display: grid; grid-template-columns: repeat(auto-fit, minmax(140px, 1fr)); gap: 10px; }
.card { background: #171522; border: 1px solid #2e2840; border-radius: 10px; padding: 10px 12px; display: grid; gap: 2px; }
.card .label { font-size: 12px; color: #a79c8c; }
.card strong { font-size: 22px; color: #ece6da; }
.form { display: grid; gap: 8px; }
table { width: 100%; border-collapse: collapse; font-size: 14px; }
th, td { text-align: left; padding: 8px 6px; border-bottom: 1px solid #2e2840; vertical-align: top; }
th { color: #a79c8c; font-weight: 500; font-size: 12px; }
td.when { color: #a79c8c; font-size: 12px; white-space: nowrap; }
a { color: #f0ce78; }
.foot { text-align: center; }`;

export const ADMIN_KO_JS = String.raw`'use strict';
(function () {
  var $ = function (id) { return document.getElementById(id); };
  var TOKEN_KEY = 'dqp-nx-admin-token';
  var token = '';
  var timer = null;

  function el(tag, cls, text) {
    var node = document.createElement(tag);
    if (cls) node.className = cls;
    if (text !== undefined) node.textContent = text;
    return node;
  }
  function clear(node) { while (node.firstChild) node.removeChild(node.firstChild); }
  function fmt(n) { return Number(n || 0).toLocaleString('ko-KR'); }
  function readStored() { try { return sessionStorage.getItem(TOKEN_KEY) || ''; } catch (e) { return ''; } }
  function writeStored(v) {
    try { if (v) sessionStorage.setItem(TOKEN_KEY, v); else sessionStorage.removeItem(TOKEN_KEY); } catch (e) { /* 저장 막힘 */ }
  }

  function AuthError() {}

  function request(path, body, method) {
    return fetch(path, { method: method || (body ? 'POST' : 'GET'), body: body,
      headers: { Authorization: 'Bearer ' + token }, cache: 'no-store', credentials: 'omit' })
      .then(function (r) {
        if (r.status === 401) throw new AuthError();
        if (!r.ok) { var e = new Error('서버가 ' + r.status + ' 로 답했어요.'); e.status = r.status; throw e; }
        return r;
      });
  }
  function api(path) { return request(path).then(function (r) { return r.json(); }); }

  function signOut(message) {
    token = '';
    writeStored('');
    if (timer) { clearInterval(timer); timer = null; }
    $('dash').hidden = true;
    $('login').hidden = false;
    $('login-error').textContent = message || '';
    $('token').value = '';
  }

  function liveSay(text) { $('live-note').textContent = text || ''; }
  function since(ms, now) {
    if (!ms) return '-';
    var m = Math.max(0, Math.round((now - ms) / 60000));
    if (m < 60) return m + '분';
    return Math.floor(m / 60) + '시간 ' + (m % 60) + '분';
  }
  function banSay(text) { $('ban-note').textContent = text || ''; }

  function loadLive() {
    return api('/admin/api/summary').then(function (s) {
      $('c-online').textContent = fmt(s.live.online);
      $('c-in-rooms').textContent = fmt(s.live.in_rooms);
      $('c-rooms').textContent = fmt(s.live.rooms);
      $('c-sessions').textContent = fmt(s.today.sessions);
      $('c-rooms-today').textContent = fmt(s.today.rooms_created);
      $('c-peak').textContent = fmt(s.today.peak_online);
      liveSay(new Date().toLocaleTimeString('ko-KR') + ' 기준');
    }).catch(function (error) {
      if (error instanceof AuthError) { signOut('비밀번호가 맞지 않아요.'); return; }
      liveSay('현황을 읽지 못했어요.');
    });
  }

  function renderOnline(data) {
    var list = $('online-list');
    clear(list);
    var players = data.players || [];
    if (!players.length) { list.appendChild(el('p', 'muted', '접속 중인 사람이 없어요.')); return; }
    var table = el('table');
    var head = el('tr');
    ['이름', '계정 번호', 'IP 주소', '국가', '버전', '방', '접속 시간', ''].forEach(function (title) {
      head.appendChild(el('th', '', title));
    });
    table.appendChild(head);
    players.forEach(function (p) {
      var tr = el('tr');
      tr.appendChild(el('td', '', p.name || '-'));
      tr.appendChild(el('td', 'when', p.account || '-'));
      tr.appendChild(el('td', 'when', p.ip || '-'));
      tr.appendChild(el('td', 'when', p.country || '-'));
      tr.appendChild(el('td', 'when', p.version || '-'));
      tr.appendChild(el('td', 'when', p.room || '-'));
      tr.appendChild(el('td', 'when', since(p.since, data.now)));
      var cell = el('td');
      if (p.banned) {
        cell.appendChild(el('span', 'muted', '차단됨'));
      } else {
        var block = el('button', 'danger', '차단');
        block.type = 'button';
        block.addEventListener('click', function () {
          block.disabled = true;
          $('ban-target').value = p.name || p.account;
          $('ban-reason').value = $('ban-reason').value || '접속자 목록에서 차단';
          addBan();
        });
        cell.appendChild(block);
      }
      tr.appendChild(cell);
      table.appendChild(tr);
    });
    list.appendChild(table);
  }

  function loadOnline() {
    return api('/admin/api/online').then(renderOnline).catch(function (error) {
      if (error instanceof AuthError) { signOut('비밀번호가 맞지 않아요.'); return; }
      var list = $('online-list');
      clear(list);
      list.appendChild(el('p', 'muted', '접속자를 읽지 못했어요.'));
    });
  }

  function renderBans(rows) {
    var list = $('ban-list');
    clear(list);
    if (!rows.length) { list.appendChild(el('p', 'muted', '차단된 사람이 없어요.')); return; }
    var table = el('table');
    var head = el('tr');
    ['차단 대상', '종류', '사유', '등록', ''].forEach(function (title) { head.appendChild(el('th', '', title)); });
    table.appendChild(head);
    rows.forEach(function (ban) {
      var tr = el('tr');
      tr.appendChild(el('td', '', ban.label));
      tr.appendChild(el('td', '', ban.kind === 'account' ? '계정 번호' : '이름'));
      tr.appendChild(el('td', '', ban.reason || '-'));
      tr.appendChild(el('td', 'when', new Date(ban.ms).toLocaleString('ko-KR')));
      var cell = el('td');
      var lift = el('button', 'danger', '풀기');
      lift.type = 'button';
      lift.addEventListener('click', function () {
        lift.disabled = true;
        banSay(ban.label + ' 차단을 푸는 중...');
        request('/admin/api/bans/' + encodeURIComponent(ban.key), null, 'DELETE').then(function () {
          banSay(ban.label + ' 차단을 풀었어요.');
          loadBans();
        }).catch(function (error) {
          lift.disabled = false;
          if (error instanceof AuthError) { signOut('비밀번호가 맞지 않아요.'); return; }
          banSay(ban.label + ' 차단을 풀지 못했어요.');
        });
      });
      cell.appendChild(lift);
      tr.appendChild(cell);
      table.appendChild(tr);
    });
    list.appendChild(table);
  }

  function loadBans() {
    return api('/admin/api/bans').then(function (r) { renderBans(r.bans || []); }).catch(function (error) {
      if (error instanceof AuthError) { signOut('비밀번호가 맞지 않아요.'); return; }
      banSay('차단 목록을 읽지 못했어요.');
    });
  }

  function addBan() {
    var target = $('ban-target').value.trim();
    if (!target) { banSay('이름이나 계정 번호를 먼저 적어 주세요.'); return; }
    var button = $('ban-add');
    button.disabled = true;
    banSay(target + ' 차단하는 중...');
    request('/admin/api/bans', JSON.stringify({ target: target, reason: $('ban-reason').value.trim() }), 'POST')
      .then(function () {
        $('ban-target').value = '';
        $('ban-reason').value = '';
        banSay(target + ' 차단했어요. 접속 중이었다면 바로 끊겼어요.');
        button.disabled = false;
        loadBans();
        loadOnline();
      }).catch(function (error) {
        button.disabled = false;
        if (error instanceof AuthError) { signOut('비밀번호가 맞지 않아요.'); return; }
        banSay(target + ' 차단하지 못했어요.');
      });
  }

  function openDashboard() {
    $('login').hidden = true;
    $('dash').hidden = false;
    $('login-error').textContent = '';
    if (timer) clearInterval(timer);
    timer = setInterval(function () { loadLive(); loadOnline(); }, 30000);
    return Promise.all([loadLive(), loadOnline(), loadBans()]);
  }

  $('login').addEventListener('submit', function (event) {
    event.preventDefault();
    var typed = $('token').value;
    if (!typed) return;
    token = typed;
    $('login-error').textContent = '확인하는 중...';
    api('/admin/api/summary').then(function () {
      if ($('remember').checked) writeStored(token);
      openDashboard();
    }).catch(function (error) {
      token = '';
      if (error instanceof AuthError) { $('login-error').textContent = '비밀번호가 맞지 않아요.'; return; }
      $('login-error').textContent = error && error.status === 503
        ? '이 서버에 관리자 비밀번호가 아직 설정되지 않았어요.'
        : '서버에 연결하지 못했어요.';
    });
  });

  $('refresh').addEventListener('click', function () { loadLive(); loadOnline(); loadBans(); });
  $('signout').addEventListener('click', function () { signOut(''); });
  $('ban-add').addEventListener('click', addBan);
  $('ban-target').addEventListener('keydown', function (e) { if (e.key === 'Enter') addBan(); });
  $('ban-reason').addEventListener('keydown', function (e) { if (e.key === 'Enter') addBan(); });

  var kept = readStored();
  if (kept) {
    token = kept;
    $('remember').checked = true;
    api('/admin/api/summary').then(openDashboard).catch(function () { signOut(''); });
  }
})();`;
