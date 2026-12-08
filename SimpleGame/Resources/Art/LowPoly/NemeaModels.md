# 네메아 모델과 애니메이션

두 번째 행성 제작 설정의 신규 등장인물, 적, 문지기 단말을 Blender로 제작했다. 리브·카엘과
일반 조사팀은 기존 모델을 재사용한다. 2026-12-08 `feat/planet2-nemea`에서 게임에 연결했다
(아래 '게임 연결 현황', 빌드·실행 검증 전).

| 대상 | GLB 식별자 | 삼각형 | 주요 클립 |
|---|---|---:|---|
| 아린 | `CH_NEM_Arin` | 2,440 | `Idle`, `Walk`, `Analyze`, `ReceiveRecord`, `PresentPad` |
| 로크 | `CH_NEM_Rook` | 4,368 | `Idle`, `Walk`, `Repair`, `ReceiveRecord` |
| 피코 | `CH_NEM_Pico` | 3,060 | `Idle`, `Walk`, `LiftClamps`, `Deliver`, `Standby`, `Warning` |
| 파편 추적자 | `EN_NEM_ShardCrawler` | 3,172 | `Idle`, `Walk`, `SlashWindup`, `Slash`, `Hit`, `Death` |
| 잔향 사수 | `EN_NEM_EchoGunner` | 1,876 | `Idle`, `Walk`, `Aim`, `Fire`, `Hit`, `Death` |
| 쇄도 파쇄기 | `EN_NEM_BreachRam` | 5,460 | `Idle`, `Walk`, `Brace`, `Charge`, `Recover`, `Hit`, `Death` |
| 봉인 방출기 | `EN_NEM_SealEmitter` | 2,204 | `Idle`, `Walk`, `Deploy`, `Discharge`, `Hit`, `Death` |
| 봉쇄 수호자 | `BOSS_NEM_SealGuardian` | 20,248 | `Idle`, `Walk`, `Run`, `ChargeWindup`, `Charge`, `BarrageWindup`, `Barrage`, `ShockwaveWindup`, `Shockwave`, `Hit`, `Death` |
| 문지기 단말 | `PROP_NEM_WardenTerminal` | 1,432 | `Locked`, `Unlock`, `Unlocked` |

분석 패드, 수리 공구, 기록 상자, 기록 모듈은 각각 별도 GLB와 편집 원본으로 제공한다.
인간의 GLB는 빈손이며 필요할 때 공용 리그의 `hand.L` 또는 `hand.R`에 소품을 붙인다.
피코의 바퀴, 집게, 기록 상자는 편집 원본에서 개별 선택할 수 있다. 기계의 장갑, 관절,
코어, 포신과 고리도 조작할 수 있도록 골격과 파트를 분리했다.

아린과 로크는 기존 인간 공용 리그의 `Idle`, `Walk`, `Run`, 좌우 90도 전환을 사용한다.
봉쇄 수호자는 기존 엘리시움 사족 경계 기계의 동일한 이동 클립을 사용한다.
수호자의 `Charge`에도 사족 달리기 다리 동작을 가져와 상체의 돌진 자세를 합쳤다.
육족, 역관절 이족, 궤도, 삼각 지지대에는 형태에 맞는 새 이동 동작을 만들었다.

- [모델 미리보기](Previews/NemeaModels.png)와 [주요 애니메이션 포즈](Previews/NemeaMotionPoses.png)는 실제 GLB를 Blender에 다시 불러와 렌더한 결과다.
- `Meshes/NEM/`에는 게임용 GLB, `Source/Nemea/`에는 개별 Blender 원본이 있다.
- [nemea_assets.json](Data/nemea_assets.json)에 전체 클립명, 길이, 반복 여부와 재사용 출처를 기록했다.
- Blender의 Z축이 위, -Y축이 전방이다. GLB는 +Y축이 위, +Z축이 전방이다.
- 보스는 2K, 나머지는 1K 표면 텍스처를 내장한다. 코어와 신호등의 재질은 분리했다.
- 이동은 제자리 클립이다. 실제 전진, 피격 판정, 경고 지면, 탄환은 게임에서 처리한다.

원본을 열면 기본 자세가 활성화된다. 리그의 Action Editor에서 동작을 선택하거나
NLA 트랙에서 클립을 확인할 수 있다. 생성 스크립트는 프로젝트의 `Tools/BuildNemea.py`이며,
Blender 4.2 LTS에서 배경 실행할 수 있다. 전체를 다시 만들려면 스크립트 뒤에 인수를
주지 않고, 일부만 다시 만들려면 `-- CH_NEM_Arin`처럼 GLB 식별자를 지정한다.

## 게임 구현 담당자 전달 사항

먼저 저장소 루트의 `AGENTS.md`와 `CODE_STYLE.md`를 확인한다. 새 구현은 `dev`에서 기능
브랜치를 만들어 진행한다. 커밋은 사용자 요청 시에만 수행하고 검증된 커밋을 `dev`에
병합한다. `Release` 반영과 원격 push는 별도 사용자 요청이 필요하다.

기획 확인 순서는 다음과 같다. 아래 경로는 저장소 루트 기준이다.

1. `게임기획서.txt` 10장: 보스 처치 시 자유 탐험 전환, 영구 스탯 상점, 일반 재생성,
   중계기의 선택형 180초 웨이브, 실패·저장·정산 규칙과 완료 조건.
2. `두번째행성_스토리_제작설정.txt` 3~6장: 아린·로크·피코·문지기·봉쇄 수호자,
   기록 회수와 NPC 협업, 장면별 대사, 열린 결말.
3. `네메아_신규몬스터_제작설정.txt`: 신규 적 4종의 공격·예고·배치·웨이브 비율과 상한.
4. 이 문서와 `Data/nemea_assets.json`: 실제 파일 경로·리그·클립명·반복 여부.

스토리 흐름과 필수 기능은 기획되어 있다. 상점 가격·상승량·상한, 적 체력·피해·생성 주기,
활성 적 수와 플레이 시간은 문서의 초안을 출발점으로 구현 담당자가 실제 플레이와 성능을
검증해 조정한다. 자산 제작 완료와 게임 내 스폰·전투·퀘스트 구현 완료는 구별한다.

권장 연결 순서는 모델·애니메이션 로딩 → 네메아 월드와 NPC 협업 → 신규 적과 보스전
→ 보스 처치 전환·열린 결말 → 상점·일반 재생성 → 선택형 웨이브·저장·정산이다.
실제 클립명은 위 메타데이터를 사용하고 기획서의 동작 설명을 임의의 클립명으로 사용하지 않는다.

HUD·메뉴의 `GameUI.cpp`, `ChapterUI.cpp`, `UiKit.h`는 기존 UI 담당 범위다.
별도 사용자 지시가 없다면 게임 상태와 조회 함수를 제공하고 UI 담당자가 연결하도록 한다.

## 전달된 인물 일러스트

아래 경로는 `SimpleGame/Resources/Textures/` 기준이다. 게임 로딩 경로와 이름을 연결하기
전까지 사용자가 전달한 원본 파일은 그대로 보존한다.

| 인물 | 원본 파일 |
|---|---|
| 아린 | `아린_전술_분석가_초상.png` |
| 로크 | `따뜻한_미소의_우주_정비공_룩.png` |
| 피코 | `친근한_중형_유틸리티_로봇_피코.png` |

세 파일은 확장자와 달리 실제로는 **WebP VP8L** 컨테이너이며 크기는 각각 1086×1448이다.
현재 `SpriteSheet`의 `stbi_load`를 통해 연결하려면 실제 PNG로 변환한 게임용 파일을 만들어야 한다.
파일 이름의 확장자만 바꾸는 것으로는 변환되지 않는다. 원본의 색과 투명도를 보존하고 변환된
파일이 게임 로더에서 열리는지 확인한다. 이번 전달 준비에서는 이미지 변환·게임 빌드·실행을 하지 않았다.

## 전달 전 확인 결과

2026-12-08 `python Tools/VerifyLowPolyAssets.py` 통과. 전체 147개 GLB 및 네메아 13종의
지오메트리·가중치·내장 텍스처·리그·필수 애니메이션 클립을 정적 검사했다.
추가로 제작 스크립트의 Python 구문, 모델·Blender 원본 경로, 인물 이미지의 컨테이너 헤더를
확인했다. 이는 C++ 로더·GPU 렌더링·게임플레이 검증 결과를 대신하지 않는다.

## 게임 연결 현황 (2026-12-08, 빌드·실행 검증 전)

- `ModelLibrary.cpp`가 `Data/nemea_assets.json`을 읽어 자산별 리그와 클립 반복 여부를 등록한다.
- `Resources/LowPolyBindings.json`에 `Nemea.*`, `Enemy.*` 바인딩을 추가했다.
  인물·적·문지기·기록 상자·기록 모듈은 위 신규 GLB를 사용한다.
- 신규 GLB가 없는 지형 소품은 기존 RUI 저폴리 자산으로 대체했다:
  `Nemea.Console`·`Plinth`·`Seal`·`Gate`·`Sanctum`·`Pillar`·`Boulder`·`Monolith`·`Fern`·
  `Grass`·`Crystal`·`Rubble`·`Tree`. 전용 소품을 만들면 바인딩의 자산 ID만 바꾸면 된다.
- 동작 연결(`GameNemea.cpp`): 적의 예고·공격 상태에 `SlashWindup/Slash`, `Aim/Fire`,
  `Brace/Charge/Recover`, `Deploy/Discharge`, 보스의 `*Windup`과 공격 클립을 재생한다.
  아린 `Analyze`·`ReceiveRecord`·`PresentPad`, 로크 `Repair`,
  피코 `Warning`·`Standby`·`LiftClamps`·`Deliver`, 문지기 `Locked`/`Unlocked`(전환 클립 `Unlock`은 미사용),
  보스 잔해 `Death`(1회)를 상황에 맞춰 사용한다. 이동은 기존 자동 걷기 동작을 따른다.
- 인물 일러스트는 실제 PNG로 변환한 `POR_NEM_Arin/Rook/Pico_Neutral.png`를 대화 초상화로 쓴다.
  원본 WebP 파일은 그대로 보존했다.
