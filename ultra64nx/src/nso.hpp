// 엔진 실행 파일(NSO) 다루기: 설정 써넣기, 바로 실행할 수 있는 NRO로 바꾸기
#pragma once
#include "bytes.hpp"
Bytes nso_with_slots(const Bytes& main, const std::string& filter, const std::string& conf, uint32_t flags);   // 빈 글이면 그 자리는 그대로 둔다
Bytes nro_new_code(const Bytes& base, const Bytes& mine);       // 앱 업데이트: 코드는 새것, 아이콘과 들어 있는 자료(개인용 패치와 표지도)는 쓰던 것
Bytes nso_to_nro(const Bytes& main, const Bytes& icon, const Bytes& nacp);
