# 아이템 제작 설정

고정 레시피로 무기·가방·제작재료·탄약·소모품을 즉시 제작한다. `Result.Quantity`는 한 번 제작할 때 지급할 양이며 1 이상의 값을 지원한다. 중첩 한도를 넘는 결과는 여러 묶음으로 나뉜다. 결과는 일반 인벤토리에 들어가며 무기와 가방은 기존 장착 기능으로 장착한다. 퀘스트 아이템은 제작 결과로 사용할 수 없다.

## 에디터에서 연결하기

1. 기존 `ASItemDefinition` 에셋으로 재료를 만든다. `ItemType = CraftingMaterial`, `MaxStackSize`는 원하는 재료 묶음 크기로 설정한다.
2. 결과는 기존 아이템 정의를 사용한다. `ItemType`은 `Weapon`, `Bag`, `CraftingMaterial`, `Ammo`, `Consumable` 중 하나다. 무기와 가방은 `MaxStackSize = 1`, 나머지는 1 이상의 중첩 한도를 사용한다. 공격 프로필·가방 용량·소모 효과 등 종류별 아이템 설정도 유효해야 한다.
3. 콘텐츠 브라우저의 **Miscellaneous → Data Asset → ASCraftingRecipeDefinition**으로 레시피를 만든다.
4. `RecipeId`에 고유 ID, `DisplayName`에 표시 이름을 지정한다. `Ingredients`에 제작재료 정의와 수량을 넣고, `Result`에는 결과 아이템 정의와 제작 수량을 지정한다. 예를 들어 재료 1개, 가방 1개, 탄약 20개를 결과로 설정할 수 있다. 결과 수량은 아이템의 중첩 한도보다 커도 된다.
5. **Miscellaneous → Data Asset → ASCraftingCatalog**으로 공용 카탈로그(예: `DA_CraftingCatalog`)를 만든다. 카탈로그의 **Recipes**에 사용할 레시피를 등록한다. 같은 ID를 두 번 등록하면 해당 ID는 사용할 수 없다. 콘텐츠 브라우저의 Validate Assets로 빈 참조, 중복 ID, 잘못된 레시피 설정을 확인할 수 있다.
6. 실제 게임에서 사용하는 PlayerController Blueprint의 **CraftingComponent → Catalog**에 이 카탈로그를 한 번 지정한다. 이후 새 레시피를 추가하거나 제거할 때는 카탈로그의 Recipes만 수정하면 된다. 여러 PlayerController Blueprint가 같은 카탈로그를 공유할 수도 있다.
7. 기본 단축키 C로 제작창을 열고 같은 키 또는 Escape로 닫는다. 인벤토리·퀘스트 탭에서도 C를 누르면 제작창으로 전환한다. 설정의 키 바인딩에서 `제작창 열기 / 닫기`를 변경할 수 있으며 Project Settings > Game > Frontend의 `Crafting Menu Key`가 기본값이다. UI 버튼이나 Enhanced Input에서 PlayerController의 `ToggleCrafting`을 호출하는 기존 경로도 유지한다.
8. 재료는 기존 전리품/시작 아이템 설정으로 지급한다. 제작 창의 목록에서 선택 → 종류별 정보, 제작 수량, 보유 수량과 오른쪽 재료별 보유/필요 수량 확인 → 제작 버튼이나 F키를 누른다. F키를 길게 눌러도 반복 제작하지 않으며, 재료·공간 등의 제작 조건은 버튼과 동일하게 검사한다. 목록은 근접 무기·원거리 무기·가방·제작재료·탄약·소모품으로 구분한다.

카탈로그를 지정하지 않았거나 레시피 목록이 비어 있으면 제작 창에 안내를 표시한다. 기본 창은 `WBP_Crafting`을 사용하며 UMG 디자이너에서 편집한다. 상시 제작법 목록·아이템 상세·재료 목록을 표시한다. 무기는 공격 정보, 가방은 추가 보관 공간, 재료·탄약·소모품은 중첩 한도를 표시한다. 기존 Blueprint 연결을 유지하기 위해 상세 정보의 ViewModel 필드 이름은 `WeaponStats`를 그대로 사용한다. 행 템플릿은 `WBP_CraftingRecipeEntry`와 `WBP_CraftingMaterialEntry`다. 목록은 창을 열 때 카탈로그에서 읽으며, 서버도 자신에게 설정된 카탈로그로 제작 요청을 검증한다.

이전 방식으로 컴포넌트의 `Available Recipes` 배열에 설정한 값이 있다면, 해당 레시피들을 새 카탈로그의 Recipes로 옮기고 컴포넌트에 Catalog를 지정해야 한다. 기존 배열 값은 자동 이전되지 않는다. 기존 Blueprint에서 배열을 직접 읽었다면 `GetAvailableRecipes` 호출로 변경한다.

## 구글시트로 레시피 관리

프로젝트의 `SheetAssetImporter`에서 레시피 DataAsset을 가져올 수 있다. 프로필의 **에셋 참조 ID 속성**을 `ItemId`로 설정하면 결과·재료 참조에 긴 에셋 경로 대신 아이템 ID를 입력한다. 재료 배열의 JSON 안에서도 `{"ItemDefinition":"Iron","Quantity":3}`처럼 사용한다. `Iron`은 에셋 이름이 아니라 해당 아이템 정의의 실제 `ItemId`여야 한다.

현재 프로젝트의 `DA_Import_Recipe` 프로필은 `PDA_Recipe_` 접두사로 에셋을 생성하며, `DA_CraftingCatalog`도 같은 에셋을 참조한다. 같은 레시피를 `DA_Recipe_`와 `PDA_Recipe_` 이름으로 중복 생성하지 않는다.

Auto Map Columns를 켜면 `RecipeId`, `DisplayName`, `Result`, `Ingredients` 열을 별도 매핑 없이 가져온다. `Result`에는 결과 아이템 ID 하나를 입력하고, `Ingredients`에는 재료 JSON 배열을 입력한다. 제작 수량도 지정하려면 `Result`를 `{"ItemDefinition":"Ammo","Quantity":20}` 같은 JSON 객체로 입력한다. ID만 입력하면 기존 수량 또는 기본값 1을 유지한다. 일부 열만 직접 매핑하면 나머지 열은 자동으로 연결된다.

레시피 클래스, 열 매핑, 예시 행, 검증과 카탈로그 등록 방법은 [Sheet Asset Importer 안내](../../../../Plugins/SheetAssetImporter/README.md)의 **제작 레시피: 에셋 경로 대신 ItemId로 참조하기**를 참고한다. 가져오기는 에디터에서 실행하며 기존 제작 코드와 UI는 저장된 레시피 에셋을 그대로 사용한다.

## Blueprint API

- `GetCraftingComponent → GetAvailableRecipes()`: 컴포넌트에 지정된 카탈로그에서 UI용 목록을 가져온다. 빈 참조와 중복 ID는 목록에서 제외한다.
- `GetCraftingComponent → CanCraft(RecipeId)`: 버튼 활성화용 사전 확인. 최종 판정은 서버가 다시 한다.
- `RequestCraft(RecipeId)`: 로컬 플레이어가 보내는 제작 요청. 재료와 결과 수량은 클라이언트에서 전달받지 않는다.
- `OnCraftingFinished(RecipeId, Result)`: 요청한 플레이어의 성공/실패 알림. 인벤토리 데이터는 기존 복제 경로로 갱신되므로 클라이언트의 `OnInventoryChanged`에서도 UI를 갱신한다.
- `CanExchangeItems / TryExchangeItems`: 인벤토리의 일괄 교환 API. 가방 슬롯만 사용하며 장착 슬롯을 소비하거나 변경하지 않는다. 실제 변경은 서버에서만 가능하다.

전체 재료 수량과 소비 후 슬롯 배치를 먼저 계산한다. 검증 실패 시 인스턴스, 수량, 슬롯을 변경하지 않는다. 성공하면 살아남은 인스턴스의 ID를 유지하고 결과 인스턴스를 추가한 뒤 기존 인벤토리 알림/복제를 실행한다. 재료 중복 행은 합산하고, 여러 스택에 나뉜 재료도 소비한다.

초기 아이템 지급과 제작 교환은 `ASInventoryMutationPlan`의 공통 배치 계산을 사용한다. 계획 계산은 실제 인벤토리를 변경하지 않으며, 적용과 변경 알림은 `ASInventoryTransactions.cpp`에서 처리한다. 장착·드롭·비동기 사용 요청 구현은 `ASInventoryActions.cpp`에 모았다.

기본 제작 창의 계산과 이벤트 구독은 `UASCraftingViewModel`이 담당한다. 인벤토리 변경, 레시피 선택, 제작 응답, 플레이어의 ASC 준비/사망 상태, 게임 단계 변경 알림으로 갱신한다. 위젯은 FieldNotify를 받아 표시와 입력을 처리하며, 닫을 때 ViewModel의 구독을 해제한다. [UI MVVM 구조와 Blueprint 연결](../UI/README.md)을 참고한다.

제작창의 일괄 미리보기는 `UASCraftingComponent::BuildPreview`를 사용한다. `FASInventorySnapshot`으로 인벤토리 상태와 보유 수량을 한 번 읽고, 각 레시피를 인벤토리의 공통 `BuildPlan` 계산으로 평가한다. `CanCraft`와 서버의 실제 교환도 같은 계산을 사용하므로 미리보기 전용 공간 계산 규칙을 따로 관리하지 않는다. 재료 소비로 생기는 빈칸, 결과물 중첩, 재료와 결과가 같은 경우도 이 계산을 따른다. 제작한 가방은 자동 장착되지 않으므로 제작 가능 공간에 새 가방의 용량을 미리 더하지 않는다. 카탈로그 목록도 ID 개수를 한 번 집계해 중복을 제외한다.

## 수동 확인 항목

제작 자동 테스트 소스와 실행 산출물은 프로젝트 정리 과정에서 제거했다. 아래 항목은 에디터에서 동작을 확인할 때 사용한다.

- 가방 포화 실패 시 재료/인스턴스 유지
- 재료 소비로 생긴 빈칸에 결과 지급, 자동 장착 없음
- 가방·재료·탄약·소모품 제작 및 여러 개 지급
- 꽉 찬 인벤토리에서 기존 묶음에 결과 합치기, 중첩 한도 초과분의 새 묶음 배치
- 결과 전체가 들어가지 않으면 재료 소모·부분 지급 없이 실패
- 결과와 같은 종류의 재료를 소비하는 레시피의 공간 미리보기
- 사전 확인에서 인벤토리 변경 없음
- 중복 재료 행 합산, 여러 스택 소비, 일부 재료 부족 시 전체 취소
- 잘못된 결과/수량 및 합산 수량 오버플로 거부
- 오래된 재요청 시 현재 재료로 재검증
- 무소유 인벤토리 변경 거부, 미등록/중복 레시피 ID 거부
- 카탈로그 공유 및 목록 변경 반영, 카탈로그 미지정 처리, 다른 카탈로그의 레시피 거부
- 카탈로그의 빈 참조/중복 ID/잘못된 레시피 검증

멀티플레이 PIE에서는 호스트와 클라이언트 각각 제작, 사망 중 요청 거부, 제작 직전 재료 버리기, 결과 무기·가방 장착까지 추가 확인한다.
