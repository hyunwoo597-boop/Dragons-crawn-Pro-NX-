#pragma once
#include <switch.h>
#ifdef __cplusplus
extern "C" {
#endif
Result title_push_record(u64 tid, const NcmContentMetaKey* key, NcmStorageId storage);   // 설치한 게임을 홈 메뉴 목록에 올린다
void title_refresh(u64 tid);      // 전에 보이던 표지와 이름을 잊게 한다
#ifdef __cplusplus
}
#endif
