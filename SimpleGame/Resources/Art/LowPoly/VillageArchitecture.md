# 엘리시움 마을별 건축

2026-12-03 `게임기획서.txt`의 다섯 구역 역할에 맞춰 제작하고 게임 배치까지 적용했다.
외관 모델 33종이며 건물 실내는 포함하지 않는다.

| 구역 | 주택 3종 | 주요 시설 3종 |
|---|---|---|
| 노마드 착륙장 | 승무원 캡슐, 조종사 복층동, 야전 숙소 | 정비 격납고, 연료 저장소, 관제 사무소 |
| 제7 주거구역 | 발코니 연립주택, 안뜰 주택, 태양열 공동주택 | 공동 급수탑, 진료소, 주민회관 |
| 정원 마을 | 박공지붕 주택, 사일로 주택, 재배자 주택 | 온실, 종자 보관소, 관개 풍차 |
| 흑항 교역 마을 | 컨테이너 주택, 적층 숙소, 부두 다락집 | 물류 창고, 화물 크레인, 교역소 |
| 첨탑 정착지 | 방호 주택, 기술자 숙소, 중계 관리 숙소 | 전력망 제어소, 신호 기록고, 추적 신호탑 |

세 복구 퀘스트는 공동 급수·전력소, 온실이 붙은 관개·수경 재배 시설,
롤러와 작업대가 있는 화물 전송·정비 거점에서 진행한다. 각 시설의 바닥은 4.9 × 4.2로,
최대 주택 폭 2.4와 깊이 2의 두 배 이상이다. 건물 외벽 가까이에서 상호작용하며,
정비와 부품 인계는 남쪽 작업 공간에서 진행된다.

[복구 시설 모델 미리보기](Previews/ElysiumQuestFacilities.png) ·
[주택과 랜드마크 미리보기](Previews/ElysiumVillageArchitecture.png) ·
[다섯 마을 실제 게임 화면](Previews/ElysiumVillageLayouts.png)

주택은 마을마다 각 종류 12채씩 총 36채이며 기존 주민 30명·빈집 6채의 소유·예약 구조를
유지한다. 골목은 마을마다 행 또는 열을 엇갈리게 배치하고, 크기와 형태를 섞었다.
랜드마크는 주택 사이 공간에 배치하며 식생이 건물에 겹치지 않게 제외한다.
흑항과 첨탑은 정원보다 식생 밀도가 낮다. 집 입구는 실제 건물 위치를 기준으로 갱신한다.

## 파일과 재생성

- `Source/ElysiumVillageArchitecture.blend`: 편집 가능한 33종 원본.
- `Meshes/ELY/Villages/*.glb`: 게임용 개별 모델, Y-up·Z-front·지면 중앙 원점.
- `Data/village_architecture.json`: 구역별 모델 목록, 형상 통계, 재생성 출처.
- `Data/asset_catalog.json`, `../../LowPolyBindings.json`: 게임 로더 등록과 시각 프로필.
- 프로젝트 `Tools/BuildVillageArchitecture.py`: 외부 에셋 없이 생성하는 원본 스크립트.
- 프로젝트 `SimpleGame/PlanetGeneration.cpp`: 주택 종류·골목·랜드마크 배치.

프로젝트 루트에서 Blender 4.2 이상으로 실행한다.

```powershell
& 'C:/Program Files/Blender Foundation/Blender 4.2/blender.exe' --background --factory-startup --python Tools/BuildVillageArchitecture.py
```

스크립트는 개별 GLB·편집 원본·두 카탈로그를 갱신한다. 직접 편집한 모델은 재생성 전에
별도로 보존해야 한다. 열린 Blender 작업에는 접근하지 않는다.
모델 전체는 10,580 삼각형이며 각 모델은 정점색·메시 1개·재질 1개다.
충돌 범위에 맞춰 균일 축척하므로 지붕이나 부속물이 보이지 않는 충돌 경계 밖으로 돌출하지 않는다.

## 검증

- `python Tools/VerifyPlanetLayout.py`: 10개 배치의 바닥 연결, 집 입구, 시설 접근, 마을 간 거리 통과.
- `python Tools/VerifyLowPolyAssets.py`: 전체 133 GLB와 33종 건축의 형상·정점색·바인딩 검사 통과.
- MSVC Release/x64 빌드 통과.
- `SimpleGame.exe --verify --no-monitor`: 64개 시드의 연결·스폰, 주민 소유·이주,
  직접/자동 배달, 복구, 전투·생존·다음 행성 전환, OpenGL 렌더링 검사 통과.
- 같은 검증에서 마을별 주택 3종의 균등 분포·랜드마크 3종·전용 복구 모델을 확인하고,
  다섯 구역의 실제 게임 화면을 `20-village-0.bmp`~`20-village-4.bmp`로 캡처했다.

자동 검증과 캡처 확인 결과이며 사용자의 직접 플레이 평가는 별도다.
