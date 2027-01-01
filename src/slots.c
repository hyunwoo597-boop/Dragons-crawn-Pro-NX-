// 제작기가 NSP를 만들 때 써넣는 빈자리들 (표식 16바이트, 자리 크기, 글자 수, 내용)
struct slot { char mark[16]; unsigned cap, len; char text[32768]; };
__attribute__((used, aligned(16))) struct slot ob_filter_slot = {"OB64FILTERSLOT1", 32768, 0, {0}};     // 사용자가 고른 화면 필터(.glsl)
struct config { char mark[16]; unsigned cap, len; char text[8192]; };
__attribute__((used, aligned(16))) struct config ob_config_slot = {"OB64CONFIGSLOT1", 8192, 0, {0}};    // 설정. 한 줄에 하나씩 이름=값
