# HUD 추가 연결

## 퀵슬롯 잔탄 표시

`WBP_InventoryBar`의 `AmmoPanel`이 무기칸 바로 아래에 남은 탄약을 표시한다.
현재 총기는 탄창을 구분하지 않으므로 장착 무기의 `AttackProfile.AmmoDefinition`에 맞는 보유 탄약을 합산한다.
잔탄이 999개를 넘으면 숫자는 `999+`로 표시하며 실제 보유량과 탄약 소모는 유지한다.
3회 공격분 이하이면 주황색, 한 번 공격할 양도 부족하면 빨간색으로 표시한다. 근접 무기나 무기 미장착 상태에서는 숨긴다.
폰트·크기·배경은 Designer에서, 상태별 색상은 Class Defaults → Inventory → Ammo → Appearance에서 수정한다.

## 캐릭터 초상화

1. 각 캐릭터의 `ASCharacterDefinition` 데이터 에셋을 엽니다.
2. `Display → Icon`에 사용할 초상화 텍스처를 지정합니다.
3. 저장합니다.

## 팀 상태 HUD 배치 수정

1. `WBP_GameHUD`의 Designer에서 `TeamStatusPanel`을 선택합니다.
2. 위치를 조정하고 저장합니다.
3. 팀원 카드의 글꼴·색상·간격은 `Core/UI/HUD/WBP_TeamMember`에서 수정합니다.
4. Compile을 누르고 저장합니다.
