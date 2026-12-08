"use strict";
const $ = (id) => document.getElementById(id);
let current = null;
let session = null;
// Checks confirmed once stay confirmed for the session (e.g. a radio line that already played).
let observed = {};

const labels = {
    title: "타이틀", explore: "탐사 중", dialogue: "대화 중", map: "지도", journal: "일지",
    pause: "일시정지", ending: "엔딩", defeat: "패배", perks: "특성 선택", shop: "정비소·스탯 상점",
    civilian: "민간 마을", pirate: "교역(해적) 마을", neutral: "중립", unknown: "미분류",
    crisis: "위기", threatened: "경계", recovering: "회복 중", quiet: "조용함",
    companion: "동료", resident: "주민", mob: "몬스터", following: "동행 이동", idle: "대기",
    talking: "대화", inactive: "비활성", telegraphing: "공격 예고", moving: "이동",
    info: "정보", warning: "주의", danger: "위험",
    restoring: "마을 복구", survival: "180초 생존전", departureReady: "출항 대기", departing: "출항",
    ruins: "유적 행성",
    murder_rumor: "살인 소문", theft_rumor: "절도 소문", disturbance: "소란", observation: "관측",
    world_created: "월드 생성", exploration_started: "탐사 시작", npc_dialogue: "NPC 대화",
    relay_restored: "마을 최종 가동", memory_found: "기억 발견", level_up: "레벨 상승",
    player_defeated: "플레이어 패배", enemy_defeated: "적 처치", courier: "편지 배달부",
    delivering: "편지 운반", migrating: "이주 중", strolling: "마을 산책", returning: "귀가 중",
    peaceful: "안정 지향", ambitious: "성공 지향", free_spirit: "자유 지향",
    letter_dispatched: "편지 출발", letter_delivered: "편지 도착", traveller_news: "여행자의 소식",
    migration_started: "이주 출발", migration_completed: "입주 완료", security_rumor: "치안 소문",
    npc_route_blocked: "주민 경로 막힘", settlement_recovery: "주거구역 급수", garden_recovery: "정원 복구",
    harbor_restored: "흑항 정비소 가동", repair_assisted: "수리 도움", perk_selected: "특성 선택",
    survival_warning: "추적 신호", survival_started: "생존전 시작", survival_completed: "생존 성공",
    village_fast_travel: "빠른 이동",
    // 네메아 (planet 2)
    crew: "탐사대", working: "분석 작업", walking: "이동 중", at_ship: "노마드 대기", covering: "엄호 사격",
    sealed: "봉인됨", investigating: "기록 모듈 조사", analyzing: "분석 중", analysisReady: "분석 결과 대기",
    bossReady: "중심부 개방", bossFight: "봉쇄 수호자 전투", complete: "스토리 완료",
    blocked: "유적에 고립", departing: "기록 운반 중", playerCarrying: "리브가 운반", delivered: "전달 완료",
    nemea_story: "네메아 이야기", nemea_boss_started: "보스전 시작", nemea_story_completed: "스토리 완료",
    nemea_wave_started: "중계기 웨이브 시작", nemea_wave_cleared: "웨이브 성공", nemea_wave_failed: "웨이브 실패",
    nemea_save_loaded: "저장 불러오기", stat_purchased: "스탯 강화"
};
const NEMEA_STAGES = ["investigating", "analyzing", "analysisReady", "bossReady", "bossFight", "complete"];
const isNemea = (w) => !!w.nemea || w.progress?.planetIndex > 0;
const label = (value) => labels[value] || value;
const fmt = (value, places = 0) => typeof value === "number" && Number.isFinite(value) ? value.toFixed(places) : "—";
const clock = (seconds) => {
    const s = Math.max(0, Math.ceil(seconds || 0));
    return Math.floor(s / 60) + ":" + String(s % 60).padStart(2, "0");
};
const node = (tag, content, className) => {
    const result = document.createElement(tag);
    if (content !== undefined) result.textContent = content;
    if (className) result.className = className;
    return result;
};
const badge = (content, kind = "") => node("span", content, "badge " + kind);
const villageName = (id) => current?.snapshot?.villages.find((v) => v.id === id)?.name || "구역 밖";
const fillList = (id, rows) => {
    $(id).replaceChildren();
    rows.forEach(([key, value, kind]) => $(id).append(node("dt", key), node("dd", value, kind || "")));
};

function setConnection(message, kind, detail) {
    $("connection").textContent = message;
    $("connection").className = "badge " + kind;
    $("received").textContent = detail;
}

/* ------------------------------------------------------------------ update check */

// Each automatic check returns {state: "ok" | "wait" | "fail", detail}. "sticky" checks stay ok
// once observed, because the evidence is a moment (a line played, a phase passed).
const AUTO_CHECKS = [
    {key: "render-native", group: "그래픽", title: "모니터 원본 해상도 렌더링", run: (w) => {
        const d = w.display;
        if (!d || !d.outputWidth) return {state: "wait", detail: "렌더 정보 수신 대기"};
        const same = d.sceneWidth === d.outputWidth && d.sceneHeight === d.outputHeight;
        return {state: same ? "ok" : "fail", detail: `화면 ${d.outputWidth}×${d.outputHeight} · 월드 ${d.sceneWidth}×${d.sceneHeight}`};
    }},
    {key: "render-msaa", group: "그래픽", title: "안티앨리어싱(MSAA)", run: (w) => {
        const d = w.display;
        if (!d || !d.outputWidth) return {state: "wait", detail: "렌더 정보 수신 대기"};
        return d.samples >= 2 ? {state: "ok", detail: d.samples + "x 적용"} :
            {state: "fail", detail: "꺼짐 (--verify 실행이거나 GPU 미지원)"};
    }},
    {key: "render-bloom", group: "그래픽", title: "빛 번짐 버퍼가 화면 비율과 일치", run: (w) => {
        const d = w.display;
        if (!d || !d.blurHeight || !d.outputHeight) return {state: "wait", detail: "렌더 정보 수신 대기"};
        const screen = d.outputWidth / d.outputHeight, blur = d.blurWidth / d.blurHeight;
        return {state: Math.abs(screen - blur) < screen * .06 ? "ok" : "fail",
            detail: `버퍼 ${d.blurWidth}×${d.blurHeight} (비율 ${fmt(blur, 2)} / 화면 ${fmt(screen, 2)})`};
    }},
    {key: "render-font", group: "그래픽", title: "게임 폰트(경기천년제목)", run: (w) =>
        !w.display ? {state: "wait", detail: "렌더 정보 수신 대기"} :
        w.display.gameFont ? {state: "ok", detail: "폰트 로드됨"} : {state: "fail", detail: "맑은 고딕으로 대체됨 · Resources/Fonts 확인"}},
    {key: "render-haze", group: "그래픽", title: "원근 안개", run: (w) =>
        w.display?.haze > 0 ? {state: "ok", detail: "강도 " + fmt(w.display.haze, 2)} : {state: "wait", detail: "월드 화면에서 확인"}},
    {key: "render-grade", group: "그래픽", title: "진행 단계별 색감 변화", sticky: true, run: (w) => {
        const d = w.display;
        if (!d) return {state: "wait", detail: "렌더 정보 수신 대기"};
        const shifted = Math.abs(d.exposure - 1) > .02 || (d.tint || []).some((t) => Math.abs(t - 1) > .03);
        return shifted ? {state: "ok", detail: "기본 톤에서 벗어난 색감 관찰됨"} :
            {state: "wait", detail: "생존전·출항·마을 가동 순간에 색이 바뀌는지 확인"};
    }},
    {key: "story-names", group: "스토리", title: "주민 이름에 번호 없음", run: (w) =>
        !w.story ? {state: "wait", detail: "스토리 정보 수신 대기"} :
        w.story.numberedResidentNames === 0 ? {state: "ok", detail: "번호 이름 0명"} :
            {state: "fail", detail: "번호 이름 " + w.story.numberedResidentNames + "명"}},
    {key: "story-radio", group: "스토리", title: "무전 재생", sticky: true, run: (w) =>
        w.story?.radioLinesPlayed > 0 ? {state: "ok", detail: "누적 " + w.story.radioLinesPlayed + "줄"} :
            {state: "wait", detail: "탐사를 시작하면 착륙 무전이 나와야 함"}},
    {key: "story-arrival", group: "스토리", title: "마을 첫 도착 무전", sticky: true, run: (w) => {
        const visited = (w.chapter?.visitedVillages || []).filter(Boolean).length;
        return visited >= 2 ? {state: "ok", detail: "방문한 마을 " + visited + "곳"} :
            {state: "wait", detail: "착륙장 밖 마을에 들어가 보기"};
    }},
    {key: "story-sera", group: "스토리", title: "세라 첫 만남 대화", sticky: true, run: (w) =>
        w.story?.metSera ? {state: "ok", detail: "만남 완료"} : {state: "wait", detail: "주거구역 광장의 세라에게 E"}},
    {key: "story-kael", group: "스토리", title: "카엘과 대화", sticky: true, run: (w) =>
        w.story?.kaelConversations > 0 ? {state: "ok", detail: w.story.kaelConversations + "회 대화"} :
            {state: "wait", detail: "카엘 곁에 멈춰 서서 E"}},
    {key: "story-memory", group: "스토리", title: "기억의 잔향 반응 대사", sticky: true, run: (w) => {
        const found = (w.story?.memories || []).filter(Boolean).length;
        return found > 0 ? {state: "ok", detail: found + " / 3 발견"} : {state: "wait", detail: "마을의 기억 조각에 E"};
    }},
    {key: "guide-skip", group: "진행", title: "완료한 마을은 목표 안내에서 제외", run: (w) => {
        const c = w.chapter;
        if (!c || c.phase !== "restoring") return {state: "wait", detail: "마을 복구 단계에서 확인"};
        const restored = c.projects.filter((p) => p.restored).length;
        if (!restored) return {state: "wait", detail: "마을 하나를 최종 가동하면 확인"};
        const guided = c.projects[c.guidedProject];
        return guided && !guided.restored ? {state: "ok", detail: "안내 대상: " + guided.village} :
            {state: "fail", detail: "완료한 마을을 가리키고 있음"};
    }},
    {key: "chase-kael", group: "진행", title: "생존전 동안 카엘이 노마드에서 충전", sticky: true, run: (w) => {
        const c = w.chapter, s = w.story;
        if (!c || !s || (c.phase !== "survival" && c.phase !== "warning")) return {state: "wait", detail: "생존전에서 확인"};
        return s.captainAtShip && s.captainToShip < 4 ? {state: "ok", detail: "노마드까지 " + fmt(s.captainToShip, 1)} :
            {state: "fail", detail: "카엘이 노마드에서 " + fmt(s.captainToShip, 1) + " 떨어져 있음"};
    }},
    {key: "chase-callouts", group: "진행", title: "생존전 진행 무전 4회", sticky: true, run: (w) => {
        const n = w.story?.survivalCallouts || 0;
        return n >= 4 ? {state: "ok", detail: "120·60·30·10초 모두 재생"} : {state: "wait", detail: n + " / 4 재생"};
    }},
    {key: "view-perks", group: "진행", title: "특성·정비소 화면 수신", sticky: true, run: (w) =>
        w.view === "perks" || w.view === "shop" ? {state: "ok", detail: label(w.view) + " 화면 데이터 수신"} :
            {state: "wait", detail: "레벨 2 특성 선택이나 정비소를 열면 확인"}},
    {key: "kael-support", group: "동료", title: "카엘 보조 사격", planet: "all", sticky: true, run: (w) => {
        const s = w.story;
        if (!s || s.captainSupport === undefined) return {state: "wait", detail: "이 빌드는 카엘 사격 정보를 보내지 않음"};
        if (!s.captainSupport) return {state: "fail", detail: "보조 사격이 꺼져 있음"};
        return s.captainShooting || s.companionProjectiles > 0 ? {state: "ok", detail: "주황 탄 " + s.companionProjectiles + "발 비행 중"} :
            {state: "wait", detail: "카엘과 함께 적에게 다가가면 확인"};
    }},
    // 네메아 (planet 2). Shown only while the game sends the nemea block.
    {key: "nemea-crew", group: "네메아", title: "아린·로크·피코 배치", planet: "nemea", run: (w) => {
        const crew = w.npcs.filter((n) => n.role === "crew");
        return crew.length === 3 ? {state: "ok", detail: crew.map((n) => n.name + " " + label(n.state)).join(" · ")} :
            {state: "fail", detail: "탐사대 " + crew.length + " / 3명"};
    }},
    {key: "nemea-seal", group: "네메아", title: "보스 준비 전 중심부 봉인", planet: "nemea", run: (w) => {
        const n = w.nemea;
        const early = NEMEA_STAGES.indexOf(n.stage) < NEMEA_STAGES.indexOf("bossReady");
        if (early) return n.coreSealed ? {state: "ok", detail: "봉인 유지 중 · " + label(n.stage)} :
            {state: "fail", detail: "보스 준비 전에 봉인이 사라짐"};
        return {state: "ok", detail: n.coreSealed ? "개방 대기" : "중심부 개방됨"};
    }},
    {key: "nemea-shop", group: "네메아", title: "로크의 스탯 상점 개방", planet: "nemea", sticky: true, run: (w) =>
        w.nemea.shop.open ? {state: "ok", detail: w.nemea.shop.available ? "지금 구매 가능" : "열림 · 전투 중 잠김"} :
            {state: "wait", detail: "전원 노드 연결이나 실행 기록 전달 후 열림"}},
    {key: "nemea-upgrade", group: "네메아", title: "스탯 강화 구매", planet: "nemea", sticky: true, run: (w) => {
        const levels = w.nemea.shop.items.map((i) => i.level);
        return levels.some((l) => l > 0) ? {state: "ok", detail: "체력 " + levels[0] + " · 공격 " + levels[1] + " · 속도 " + levels[2] + "단계"} :
            {state: "wait", detail: "로크와 대화해 고철로 강화"};
    }},
    {key: "nemea-travel", group: "네메아", title: "방문 구역 빠른 이동", planet: "nemea", sticky: true, run: (w) =>
        w.events.some((e) => e.kind === "village_fast_travel") ? {state: "ok", detail: "빠른 이동 기록 확인"} :
            {state: "wait", detail: (w.nemea.canFastTravel ? "지금 가능 · " : "지금 불가 · ") + "지도(M)에서 방문한 구역 클릭"}},
    {key: "nemea-boss", group: "네메아", title: "봉쇄 수호자 처치", planet: "nemea", sticky: true, run: (w) => {
        const b = w.nemea.boss;
        return b.defeated ? {state: "ok", detail: "스토리 완료"} :
            w.nemea.stage === "bossFight" ? {state: "wait", detail: "전투 중 · " + b.phase + "페이즈 · HP " + fmt(b.health) + " / " + fmt(b.maxHealth)} :
                {state: "wait", detail: label(w.nemea.stage)};
    }},
    {key: "nemea-wave", group: "네메아", title: "중계기 웨이브 적 수 상한", planet: "nemea", sticky: true, run: (w) => {
        const v = w.nemea.wave;
        if (!v.active) return v.cleared ? {state: "ok", detail: v.cleared + "회 성공"} : {state: "wait", detail: "보스 처치 후 중계기에서 웨이브 시작"};
        return v.enemies <= v.enemyLimit ? {state: "ok", detail: "웨이브 적 " + v.enemies + " / " + v.enemyLimit} :
            {state: "fail", detail: "상한 초과 " + v.enemies + " / " + v.enemyLimit};
    }},
];
// Checks without a planet field belong to the first planet (엘리시움).
const checksFor = (world) => AUTO_CHECKS.filter((c) =>
    c.planet === "all" || (c.planet === "nemea") === isNemea(world));

// Presentation changes that telemetry cannot see: ticked by hand, saved in the browser.
const MANUAL_CHECKS = [
    ["hud", "HUD 개편", "목표·미니맵·체력·스킬이 네 모서리에 정리됨"],
    ["aim", "총 제거 · 조준 표시", "손의 총이 사라지고 화살표·점선·사거리선이 보임"],
    ["shadow", "부드러운 그림자", "캐릭터·건물 발밑 그림자가 바깥으로 퍼짐"],
    ["rim", "모델 윤곽광", "캐릭터 가장자리에 청록 윤곽광"],
    ["silhouette", "건물 뒤 리브 실루엣", "가려지면 청록 윤곽이 보임"],
    ["text-outline", "월드 글자 테두리", "주민 이름·데미지 숫자에 어두운 테두리"],
    ["hit", "피격 흔들림·붉은 번쩍임", "맞으면 화면이 흔들리고 가장자리가 붉어짐"],
    ["sparks", "처치 파편", "적 처치 시 파편이 튐"],
    ["dash", "회피 잔상", "Space 회피 경로에 청록 잔상"],
    ["radio-ui", "무전 창", "왼쪽 아래에 초상화·이름·대사가 흐름"],
    ["resident-lines", "주민 대사", "마을·복구 상태별로 다른 말을 함"],
    ["ending", "엔딩 작별 인사", "세라·미라·레온의 인사와 'L' 단서"],
    ["kael-fire", "카엘 엄호 사격 연출", "주황 탄이 날아가고 카엘이 쏜 방향을 바라봄"],
    ["nemea-open", "네메아 오픈 맵", "구역 사이가 벽 없이 이어지고 황야 랜드마크가 보임"],
    ["nemea-shop-ui", "네메아 상점 안내", "정비대 머리 위 표시·지도 초록 아이콘·로크 대화로 상점 열림"],
    ["nemea-boss-fx", "봉쇄 수호자 전투 연출", "페이즈 전환과 범위 공격 경고가 보임"],
];
const MANUAL_KEY = "star-drifter-monitor-manual-checks";
const manualState = () => {
    try { return JSON.parse(localStorage.getItem(MANUAL_KEY)) || {}; } catch { return {}; }
};

function renderManualChecks() {
    const state = manualState();
    $("manual-checks").replaceChildren();
    MANUAL_CHECKS.forEach(([key, title, hint]) => {
        const box = node("input");
        box.type = "checkbox";
        box.checked = !!state[key];
        box.addEventListener("change", () => {
            const next = manualState();
            next[key] = box.checked;
            localStorage.setItem(MANUAL_KEY, JSON.stringify(next));
            updateScores();
        });
        const text = node("span");
        text.append(node("strong", title), node("small", hint));
        const item = node("label");
        item.append(box, text);
        $("manual-checks").append(item);
    });
    updateScores();
}

let autoResult = {ok: 0, total: 0};
function updateScores() {
    const state = manualState();
    const done = MANUAL_CHECKS.filter(([key]) => state[key]).length;
    $("auto-score").textContent = `자동 ${autoResult.ok} / ${autoResult.total}`;
    $("manual-score").textContent = `직접 ${done} / ${MANUAL_CHECKS.length}`;
}

function renderChecks(world) {
    $("auto-checks").replaceChildren();
    let ok = 0;
    const checks = checksFor(world);
    checks.forEach((check) => {
        let result = check.run(world);
        if (check.sticky) {
            if (result.state === "ok") observed[check.key] = result.detail;
            else if (observed[check.key] && result.state !== "fail") result = {state: "ok", detail: observed[check.key] + " (이번 세션에서 확인)"};
        }
        if (result.state === "ok") ok++;
        const card = node("article", undefined, "check " + result.state);
        const icon = node("span", result.state === "ok" ? "✓" : result.state === "fail" ? "!" : "…", "icon");
        const body = node("div");
        body.append(node("span", check.group, "group"), node("strong", check.title), node("p", result.detail));
        card.append(icon, body);
        $("auto-checks").append(card);
    });
    autoResult = {ok, total: checks.length};
    updateScores();
}

/* ------------------------------------------------------------------ chapter / story */

function renderChapter(world) {
    const nemea = isNemea(world);
    $("chapter-panel").classList.toggle("hidden", nemea);
    $("nemea-panel").classList.toggle("hidden", !nemea);
    if (nemea) {
        renderNemea(world);
        return;
    }
    const c = world.chapter;
    if (!c) {
        $("projects").replaceChildren(node("p", "이 게임 빌드는 챕터 정보를 보내지 않습니다.", "empty"));
        return;
    }
    $("phase-badge").textContent = label(c.phase);
    $("phase-badge").className = "badge " + (c.phase === "survival" || c.phase === "warning" ? "bad" :
        c.phase === "departureReady" ? "ok" : "accent");
    const chase = c.phase === "warning" || c.phase === "survival" || c.phase === "departureReady";
    $("survival").classList.toggle("hidden", !chase);
    $("survival").classList.toggle("done", c.phase === "departureReady");
    if (chase) {
        $("survival-label").textContent = c.phase === "warning" ? "추격 시작까지" :
            c.phase === "survival" ? "도약 충전까지 생존" : "충전 완료 · 노마드 탑승 대기";
        $("survival-time").textContent = c.phase === "warning" ? clock(c.warningRemaining) : clock(c.survivalRemaining);
        $("survival-bar").style.width = ((1 - c.survivalRemaining / 180) * 100) + "%";
    }
    $("projects").replaceChildren();
    c.projects.forEach((p, index) => {
        const card = node("article", undefined, "project" + (index === c.guidedProject && c.phase === "restoring" ? " guided" : ""));
        if (index === c.guidedProject && c.phase === "restoring") card.append(node("span", "◆ 안내 중", "guide"));
        const steps = node("div", undefined, "steps");
        steps.append(badge(p.facilityComplete ? "시설 가동" : "시설 정지", p.facilityComplete ? "ok" : ""),
            badge(p.restored ? "최종 가동" : p.ready ? "가동 가능" : "조건 미달", p.restored ? "ok" : p.ready ? "accent" : ""));
        card.append(node("h4", p.village), node("p", p.stage), steps);
        $("projects").append(card);
    });
    const perkNames = ["관통 사격", "회피 사격", "회수 전문가"];
    const perks = (c.perks || []).map((owned, i) => owned ? perkNames[i] : null).filter(Boolean);
    fillList("player-dl", [
        ["리브", "Lv." + world.player.level + " · HP " + fmt(world.player.health) + " / " + fmt(world.player.maxHealth)],
        ["특성", perks.length ? perks.join(", ") : "없음" + (c.pendingPerks ? " (선택 대기 " + c.pendingPerks + ")" : "")],
        ["고철 / 비상 보급", (world.player.scrap ?? "—") + " / " + (world.player.supplies ?? "—")],
        ["무기 강화 / 회피 쿨타임", "+" + world.player.weaponTier + " / " + (c.dashCooldown > 0 ? fmt(c.dashCooldown, 1) + "초" : "준비")],
        ["기억 / 처치", world.progress.memoriesFound + " / 3 · " + world.player.kills + "마리"],
    ]);
}

function renderNemea(world) {
    const n = world.nemea;
    if (!n) {
        $("nemea-progress").textContent = "이 게임 빌드는 네메아 진행 정보를 보내지 않습니다.";
        return;
    }
    const index = NEMEA_STAGES.indexOf(n.stage);
    $("nemea-stage").textContent = label(n.stage);
    $("nemea-stage").className = "badge " + (n.stage === "bossFight" || n.wave.active ? "bad" : n.stage === "complete" ? "ok" : "accent");
    $("nemea-steps").replaceChildren(...NEMEA_STAGES.map((stage, i) =>
        node("span", (i < index ? "✓ " : "") + label(stage), "chip" + (i < index ? " on" : i === index ? " now" : ""))));
    // One progress bar for whatever is timed right now: wave, boss, or the analysis.
    let bar = null;
    if (n.wave.active) {
        bar = n.wave.warning > 0 ? ["웨이브 시작까지", fmt(n.wave.warning, 1) + "초", 0] :
            ["중계기 방어 · 처치 " + n.wave.kills, clock(n.wave.remaining), 1 - n.wave.remaining / n.wave.duration];
    } else if (n.stage === "bossFight") {
        bar = ["봉쇄 수호자 " + n.boss.phase + "페이즈", fmt(n.boss.health) + " / " + fmt(n.boss.maxHealth),
            n.boss.maxHealth ? n.boss.health / n.boss.maxHealth : 0];
    } else if (n.stage === "analyzing") {
        bar = ["아린·로크·피코 분석", fmt(n.story.analysisTime, 1) + " / " + fmt(n.story.analysisSeconds) + "초",
            n.story.analysisTime / n.story.analysisSeconds];
    }
    $("nemea-bar").classList.toggle("hidden", !bar);
    if (bar) {
        $("nemea-bar-label").textContent = bar[0];
        $("nemea-bar-value").textContent = bar[1];
        $("nemea-bar-fill").style.width = Math.max(0, Math.min(1, bar[2])) * 100 + "%";
    }
    $("nemea-progress").textContent = n.progressText + (n.hint ? " · " + n.hint : "");
    const s = n.story;
    fillList("nemea-dl", [
        ["리브", "Lv." + world.player.level + " · HP " + fmt(world.player.health) + " / " + fmt(world.player.maxHealth) +
            " · 고철 " + (world.player.scrap ?? "—")],
        ["아린 첫 만남", s.metArin ? "완료" : "아직", s.metArin ? "ok" : ""],
        ["기록 모듈", s.modulesDelivered + " / 2 · 원본 " + (s.originalDelivered ? "전달" : "미전달") +
            " · 실행 기록 " + (s.executionDelivered ? (s.executionByPlayer ? "리브가 전달" : "피코가 전달") : "미전달")],
        ["피코", label(s.pico) + (s.picoPowered ? " · 전원 연결됨" : "")],
        ["중심부 봉인", n.coreSealed ? "봉인" : "개방", n.coreSealed ? "" : "ok"],
        ["빠른 이동", n.canFastTravel ? "가능" : "불가 (보스전·웨이브)"],
        ["중계기 웨이브", n.wave.round + "회 시도 · " + n.wave.cleared + "회 성공" +
            (n.wave.round && !n.wave.active ? " · 직전 " + (n.wave.lastSucceeded ? "성공 +" + n.wave.lastScrap + " 고철" : "실패") : "")],
        ["엔딩", s.endingSeen ? "확인" : s.returnTalked ? "귀환 대화 완료" : "아직"],
    ]);
    const shopNames = ["최대 체력 +12", "공격력 +8%", "이동 속도 +4%"];
    $("nemea-shop").replaceChildren(...n.shop.items.map((item, i) => {
        const card = node("article", undefined, "project" + (item.nextCost === null ? " maxed" : ""));
        const steps = node("div", undefined, "steps");
        steps.append(badge(item.level + " / " + item.maxLevel + "단계", item.level ? "ok" : ""),
            badge(item.nextCost === null ? "최대" : "다음 " + item.nextCost + " 고철",
                item.nextCost !== null && world.player.scrap >= item.nextCost && n.shop.available ? "accent" : ""));
        card.append(node("h4", shopNames[i]), node("p", !n.shop.open ? "상점 잠김" : n.shop.available ? "구매 가능" : "전투 중 구매 불가"), steps);
        return card;
    }));
    $("nemea-camps").replaceChildren(...n.camps.map((camp) => {
        const item = node("div", undefined, "camp" + (camp.story ? " story" : "") + (camp.alive ? "" : " cleared"));
        item.append(node("strong", camp.name), node("span", camp.alive ? "생존 " + camp.alive + "마리" :
            camp.respawn > 0 ? "재생성 대기 " + fmt(camp.respawn) + " / 30초" : "정리됨"));
        return item;
    }));
}

function renderStory(world) {
    const s = world.story;
    if (!s) return;
    $("radio-speaker").textContent = s.radio ? s.radio.speaker : "—";
    $("radio-text").textContent = s.radio ? s.radio.text : "재생 중인 무전이 없습니다.";
    $("radio-text").className = s.radio ? "" : "muted";
    $("radio-queue").textContent = s.radioQueued > 1 ? "대기 " + (s.radioQueued - 1) + "줄" : "";
    $("dialogue-speaker").textContent = s.dialogue ? s.dialogue.speaker : "—";
    $("dialogue-text").textContent = s.dialogue ? s.dialogue.text : "열린 대화가 없습니다.";
    $("dialogue-text").className = s.dialogue ? "" : "muted";
    const memoryNames = ["항해 기록", "정원의 편지", "삭제된 명령"];
    const support = s.captainSupport === undefined ? "정보 없음" : !s.captainSupport ? "꺼짐" :
        s.captainShooting ? "엄호 사격 중 · 탄 " + s.companionProjectiles + "발" :
            "대기 · 다음 사격 " + (s.captainShotCooldown > 0 ? fmt(s.captainShotCooldown, 1) + "초" : "준비");
    const rows = [
        ["카엘", s.captainAtShip ? "노마드에서 충전 중" : s.captainNearby ? "곁에 있음 · E로 대화 가능" : "동행 중"],
        ["카엘 보조 사격", support, s.captainSupport === false ? "bad" : s.captainShooting ? "ok" : ""],
        ["카엘과 대화", s.kaelConversations + "회"],
        ["무전 누적", s.radioLinesPlayed + "줄" + (isNemea(world) ? "" : " · 생존전 무전 " + s.survivalCallouts + " / 4")],
    ];
    if (isNemea(world)) {
        rows.push(["네메아 기록", (world.nemea?.story.historyLines ?? 0) + "줄"]);
    } else {
        rows.push(["세라 첫 만남", s.metSera ? "완료" : "아직", s.metSera ? "ok" : ""],
            ["기억의 잔향", (s.memories || []).map((f, i) => (f ? "● " : "○ ") + memoryNames[i]).join("  ")],
            ["번호 이름 주민", s.numberedResidentNames + "명", s.numberedResidentNames ? "bad" : "ok"]);
    }
    fillList("story-dl", rows);
    $("visited").replaceChildren();
    (world.chapter?.visitedVillages || []).forEach((visited, id) =>
        $("visited").append(node("span", villageName(id), "chip" + (visited ? " on" : ""))));
}

function renderDisplay(world) {
    const d = world.display;
    if (!d) {
        fillList("display-dl", [["렌더 정보", "이 게임 빌드는 보내지 않습니다."]]);
        return;
    }
    const native = d.sceneWidth === d.outputWidth && d.sceneHeight === d.outputHeight;
    fillList("display-dl", [
        ["화면 출력", d.outputWidth + " × " + d.outputHeight],
        ["월드 렌더", d.sceneWidth + " × " + d.sceneHeight + (native ? " (원본)" : " (축소)"), native ? "ok" : "bad"],
        ["안티앨리어싱", d.samples >= 2 ? d.samples + "x MSAA" : "꺼짐", d.samples >= 2 ? "ok" : "bad"],
        ["빛 번짐 버퍼", d.blurWidth + " × " + d.blurHeight],
        ["폰트", d.gameFont ? "경기천년제목" : "맑은 고딕(대체)", d.gameFont ? "ok" : "bad"],
        ["원근 안개", d.haze > 0 ? "강도 " + fmt(d.haze, 2) : "꺼짐"],
    ]);
    const tint = d.tint || [1, 1, 1];
    const channel = (t) => Math.round(Math.max(0, Math.min(1, .5 * t * d.exposure)) * 255);
    $("grade-swatch").style.background = `rgb(${channel(tint[0])},${channel(tint[1])},${channel(tint[2])})`;
    $("grade-text").textContent = `노출 ${fmt(d.exposure, 2)} · 채도 ${fmt(d.saturation, 2)} · 틴트 ${tint.map((t) => fmt(t, 2)).join(" / ")}`;
}

function renderPerformance(world) {
    $("fps").textContent = fmt(world.performance.fps, 1);
    $("draw-calls").textContent = fmt(world.performance.averageDrawCalls, 1);
    $("last-draw").textContent = "직전 프레임 " + world.performance.lastDrawCalls + " calls";
    $("actor-count").textContent = world.counts.npcs + " / " + world.counts.mobs;
    $("actor-total").textContent = "비활성 포함 " + world.counts.npcsIncludingInactive + " / " + world.counts.mobsIncludingInactive;
    const p = world.performance;
    // Frame budget for 60 FPS is 16.7 ms. A large swap wait means the GPU is the limit;
    // large update/render times mean the CPU is.
    // With vsync a fast frame also waits in swap, so only judge frames that miss the budget.
    const bottleneck = p.frameMs === undefined || p.frameMs === null ? "—" :
        p.frameMs <= 17.5 ? "여유 있음 (60fps 유지)" :
        p.swapMs > (p.updateMs + p.renderMs) ? "GPU 쪽 (그리기 완료 대기)" : "CPU 쪽 (게임 계산·그리기 명령)";
    fillList("perf-dl", [
        ["프레임 시간 (60fps = 16.7ms)", p.frameMs === undefined || p.frameMs === null ? "—" : fmt(p.frameMs, 1) + " ms",
            p.frameMs > 17.5 ? "bad" : p.frameMs ? "ok" : ""],
        ["게임 계산 / 그리기 명령 / GPU 대기", [p.updateMs, p.renderMs, p.swapMs].map((v) => fmt(v, 1)).join(" / ") + " ms"],
        ["병목 추정", bottleneck],
        ["평균 인스턴스 / 드로우콜", fmt(world.performance.averageInstancesPerDraw, 1)],
        ["전체 액터", world.counts.actors],
        ["탄환 / 전리품", world.counts.projectiles + " / " + world.counts.loot],
        ["운반 중인 편지 / 누적 전달", (world.letters || []).length + "건 / " + (world.planet?.lettersDelivered ?? "—") + "건"],
    ]);
    const samples = current.history || [];
    const peak = Math.max(60, ...samples.map((s) => s.fps || 0));
    const points = samples.map((s, index) => s.fps === null ? null :
        [(index / Math.max(samples.length - 1, 1)) * 390 + 5, 85 - s.fps / peak * 75]);
    $("fps-chart").replaceChildren();
    const valid = points.filter(Boolean);
    if (valid.length) $("fps-chart").append(svgNode("polyline", {points: valid.map((p) => p.join(",")).join(" ")}));
}

/* ------------------------------------------------------------------ villages / map / actors / events */

function renderVillages(world) {
    $("villages").replaceChildren();
    world.villages.forEach((v) => {
        const card = node("article", undefined, "village " + v.mood);
        card.append(node("h3", v.name), node("p", label(v.alignment) + " · 설정값", "alignment"),
            badge(label(v.mood), v.mood === "crisis" ? "danger" : v.mood === "threatened" ? "warning" : v.mood === "sealed" ? "info" : "ok"),
            node("p", "NPC " + v.npcCount + "　/　몹 " + v.mobCount),
            node("p", v.residentCount === undefined ? "" : "거주민 " + v.residentCount + "명 · 빈집 " + v.vacantHomes + " · 예약 " + v.reservedHomes),
            node("p", isNemea(world) ? (v.mood === "sealed" ? "균열 너머 · 다리 봉인" : "네메아 구역") :
                v.relayRestored === null ? "복구 대상 아님" : v.relayRestored ? "최종 가동 완료" : "최종 가동 전", "muted"));
        $("villages").append(card);
    });
    const selected = $("village-filter").value;
    $("village-filter").replaceChildren(new Option("전체", "all"), new Option("구역 밖", "-1"));
    world.villages.forEach((v) => $("village-filter").add(new Option(v.name, String(v.id))));
    if ([...$("village-filter").options].some((option) => option.value === selected)) $("village-filter").value = selected;
}

function renderEntities() {
    const world = current?.snapshot;
    if (!world) return;
    const group = $("entity-kind").value;
    const items = group === "all" ? [...world.npcs, ...world.mobs] : world[group];
    const query = $("search").value.toLocaleLowerCase();
    const village = $("village-filter").value;
    const rows = items.filter((e) =>
        (e.name.toLocaleLowerCase().includes(query) || String(e.id).includes(query)) &&
        (village === "all" || String(e.villageId) === village));
    $("entities").replaceChildren();
    rows.forEach((entity) => {
        const row = node("tr");
        const name = node("td");
        name.append(node("strong", entity.name), node("small", "#" + entity.id));
        if (entity.homeId) name.append(node("small", label(entity.disposition) + " · 집 #" + entity.homeId));
        const health = entity.health === null || entity.health === undefined ? "—" :
            fmt(entity.health) + " / " + fmt(entity.maxHealth);
        row.append(name, node("td", label(entity.role)), node("td", label(entity.state)),
            node("td", entity.residentVillageId === undefined ? villageName(entity.villageId) :
                "거주: " + villageName(entity.residentVillageId) + " / 현재: " + villageName(entity.villageId) +
                (entity.destinationVillageId >= 0 ? " → " + villageName(entity.destinationVillageId) : "")), node("td", health),
            node("td", fmt(entity.position.x, 1) + ", " + fmt(entity.position.y, 1)),
            node("td", (entity.visible ? "보임" : "숨김") + " / " + (entity.active ? "활성" : "비활성")));
        $("entities").append(row);
    });
    if (!rows.length) {
        const cell = node("td", "표시할 개체가 없습니다.", "empty");
        cell.colSpan = 7;
        const row = node("tr");
        row.append(cell);
        $("entities").append(row);
    }
}

function allEvents() {
    return [...(current?.snapshot?.events || []), ...(current?.externalEvents || [])]
        .reverse().sort((a, b) => b.gameTime - a.gameTime);
}

function renderEvents() {
    const severity = $("severity-filter").value, source = $("source-filter").value;
    const events = allEvents().filter((e) =>
        (severity === "all" || e.severity === severity) && (source === "all" || e.source === source));
    $("events").replaceChildren();
    events.forEach((event) => {
        const item = node("article", undefined, "event");
        const body = node("div"), meta = node("div", undefined, "meta");
        meta.append(badge(label(event.severity), event.severity), node("strong", label(event.kind)),
            node("span", event.source === "game" ? "게임 기록" : "외부 제보 · 미확인"),
            node("span", villageName(event.villageId)));
        body.append(meta, node("p", event.message));
        item.append(node("span", fmt(event.gameTime, 1) + " s", "time"), body);
        $("events").append(item);
    });
    if (!events.length) $("events").append(node("p", "선택한 조건에 맞는 사건이 없습니다.", "empty"));
}

function svgNode(tag, attributes) {
    const element = document.createElementNS("http://www.w3.org/2000/svg", tag);
    for (const [key, value] of Object.entries(attributes)) element.setAttribute(key, String(value));
    return element;
}

function renderMap(world) {
    const map = $("world-map");
    map.replaceChildren();
    const bounds = world.villages.map((v) => v.bounds).filter(Boolean);
    // Open maps (네메아) have actors far outside the zone boxes; keep them in view.
    [world.player, ...world.npcs, ...world.mobs].forEach((e) => e?.position &&
        bounds.push({x0: e.position.x, y0: e.position.y, x1: e.position.x, y1: e.position.y}));
    if (bounds.length) {
        const x = Math.min(...bounds.map((b) => b.x0)) - 1;
        const y = Math.min(...bounds.map((b) => b.y0)) - 1;
        const width = Math.max(...bounds.map((b) => b.x1)) - x + 1;
        const height = Math.max(...bounds.map((b) => b.y1)) - y + 1;
        map.setAttribute("viewBox", [x, y, width, height].join(" "));
    }
    const extent = bounds.length ? Math.max(...bounds.map((area) => area.x1 - area.x0), 10) : 10;
    (world.roads || []).forEach((road) => {
        const a = world.villages.find((v) => v.id === road.from)?.bounds;
        const b = world.villages.find((v) => v.id === road.to)?.bounds;
        if (!a || !b) return;
        const x1 = (a.x0 + a.x1) / 2, y1 = (a.y0 + a.y1) / 2;
        const x2 = (b.x0 + b.x1) / 2, y2 = (b.y0 + b.y1) / 2;
        map.append(svgNode("polyline", {points: `${x1},${y1} ${x2},${y1} ${x2},${y2}`,
            fill: "none", stroke: "#4c5a66", "stroke-width": .7}));
    });
    world.villages.forEach((v) => {
        if (!v.bounds) return;
        const b = v.bounds;
        map.append(svgNode("rect", {x: b.x0, y: b.y0, width: b.x1 - b.x0, height: b.y1 - b.y0, rx: .2}));
        const text = svgNode("text", {x: b.x0 + .3, y: b.y0 + .7});
        text.textContent = v.name;
        text.style.fontSize = String(extent * .09) + "px";
        map.append(text);
    });
    const mapWidth = bounds.length ? Math.max(...bounds.map((b) => b.x1)) - Math.min(...bounds.map((b) => b.x0)) : 30;
    function point(entity, kind, radius) {
        const dot = svgNode("circle", {cx: entity.position.x, cy: entity.position.y,
            r: radius * Math.max(1, mapWidth / 45), class: kind + (entity.active ? "" : " inactive")});
        const title = svgNode("title", {});
        title.textContent = (entity.name || "리브") + (entity.state ? " / " + label(entity.state) : "");
        dot.append(title);
        map.append(dot);
    }
    world.mobs.forEach((entity) => point(entity, entity.elite || entity.camp === -4 ? "mob elite" : "mob", .17));
    world.npcs.forEach((entity) => point(entity, "npc", .22));
    point(world.player, "player", .3);
}

/* ------------------------------------------------------------------ main render loop */

function renderStatus(world) {
    $("s-view").textContent = label(world.view);
    const c = world.chapter;
    const n = world.nemea;
    $("s-phase").textContent = n ? (n.wave.active ? "중계기 웨이브 " + clock(n.wave.remaining) : "네메아 · " + label(n.stage)) :
        !c ? "—" : c.phase === "survival" ? "생존전 " + clock(c.survivalRemaining) :
        c.phase === "restoring" ? "마을 복구 " + world.progress.restoredRelays + " / 3" : label(c.phase);
    $("s-objective").textContent = world.progress.objective;
    $("s-region").textContent = world.progress.region;
    $("s-fps").textContent = fmt(world.performance.fps, 0);
}

function render(data) {
    current = data;
    const world = data.snapshot;
    if (!world) {
        session = null;
        ["s-view", "s-phase", "s-objective", "s-region", "s-fps", "fps", "draw-calls", "actor-count"].forEach((id) => $(id).textContent = "—");
        $("auto-checks").replaceChildren(node("p", "게임 데이터를 기다리는 중입니다.", "empty"));
        $("raw-json").textContent = JSON.stringify(data, null, 2);
        $("notice").className = "notice";
        setConnection("수신 대기", "", "수신 서버 연결됨 · 게임을 실행하세요.");
        $("notice").textContent = "아직 게임에서 받은 JSON이 없습니다. 게임과 수신기의 포트를 확인하세요.";
        return;
    }
    if (session !== world.sessionId) {
        session = world.sessionId;
        observed = {};
        $("send-result").textContent = "새 세션입니다. 외부 사건 전송 전 sessionId를 확인하세요.";
    }
    setConnection(data.stale ? "게임 수신 끊김" : "실시간 수신", data.stale ? "stale" : "live",
        "최근 수신 " + new Date(data.receivedAt).toLocaleTimeString("ko-KR") + " · " + fmt(data.ageSeconds, 1) + "초 전");
    $("notice").className = data.stale ? "notice stale" : "notice";
    $("notice").textContent = data.stale ? "3초 이상 새 메시지가 없습니다. 아래는 마지막 수신 상태입니다." :
        "게임 시간 " + fmt(world.gameTime, 1) + "s · SEED " + world.mapSeed + " · JSON #" + world.sequence;
    $("world-meta").textContent = world.villages.length + "개 구역 · 거주민 " + (world.planet?.residents ?? "—") + "명";
    renderStatus(world);
    renderChecks(world);
    renderChapter(world);
    renderStory(world);
    renderDisplay(world);
    renderPerformance(world);
    renderVillages(world);
    renderEntities();
    renderEvents();
    renderMap(world);
    $("raw-json").textContent = JSON.stringify(data, null, 2);
}

async function poll() {
    try {
        const response = await fetch("/api/state", {cache: "no-store", signal: AbortSignal.timeout(2500)});
        if (!response.ok) throw new Error("HTTP " + response.status);
        render(await response.json());
    } catch (error) {
        setConnection("수신 서버 연결 끊김", "stale", error.message);
        $("notice").className = "notice stale";
        $("notice").textContent = "수신 서버에 연결할 수 없습니다. Monitor.cmd 실행 상태를 확인하세요. 기존 표시는 마지막 수신 데이터입니다.";
    } finally {
        setTimeout(poll, 500); // no overlapping fetches or unbounded reconnect queues
    }
}

["search", "entity-kind", "village-filter"].forEach((id) => $(id).addEventListener("input", renderEntities));
["severity-filter", "source-filter"].forEach((id) => $(id).addEventListener("change", renderEvents));
$("reset-manual").addEventListener("click", () => {
    localStorage.removeItem(MANUAL_KEY);
    renderManualChecks();
});
$("fill-example").addEventListener("click", () => {
    if (!current?.snapshot) {
        $("send-result").textContent = "게임 JSON을 먼저 수신해야 합니다.";
        return;
    }
    $("event-json").value = JSON.stringify({
        schemaVersion: 1, type: "world_event", sessionId: current.snapshot.sessionId,
        kind: "observation", severity: "info",
        villageId: current.snapshot.villages[0]?.id ?? -1,
        message: "[수동 테스트] 관측 메모 예시 · 확인되지 않은 제보"
    }, null, 2);
    $("send-result").textContent = "예시를 채웠습니다. 아직 전송하지 않았습니다.";
});
$("send-event").addEventListener("click", async () => {
    $("send-event").disabled = true;
    try {
        const data = JSON.parse($("event-json").value);
        const response = await fetch("/api/events", {method: "POST", headers: {"Content-Type": "application/json"},
            body: JSON.stringify(data), signal: AbortSignal.timeout(3000)});
        const result = await response.json();
        if (!response.ok) throw new Error(result.error || "HTTP " + response.status);
        $("send-result").textContent = "미확인 제보로 수신했습니다. 게임 상태는 변경하지 않았습니다.";
    } catch (error) {
        $("send-result").textContent = "수신 실패: " + error.message;
    } finally {
        $("send-event").disabled = false;
    }
});
renderManualChecks();
poll();
