// 사용자가 고른 화면 필터(.glsl)가 들어갈 빈자리. 제작기가 NSP를 만들 때 여기에 써넣는다 (표식 16바이트, 자리 크기, 글자 수, 내용)
struct slot { char mark[16]; unsigned cap, len; char text[32768]; };
__attribute__((used, aligned(16))) struct slot ob_filter_slot = {"OB64FILTERSLOT1", 32768, 0, {0}};
