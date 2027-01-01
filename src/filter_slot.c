// 사용자가 고른 화면 필터(.glsl)가 들어갈 빈자리. 제작기가 NSP를 만들 때 여기에 써넣는다 (표식 16바이트, 자리 크기, 글자 수, 내용)
struct slot { char mark[16]; unsigned cap, len; char text[32768]; };
__attribute__((used, aligned(16))) struct slot ob_filter_slot = {"OB64FILTERSLOT1", 32768, 0, {0}};
// 제작기가 고르는 설정. 1 = 타이틀 그림의 번역자 표기를 지움 (개인용 제작기에서만 켠다)
struct option { char mark[16]; unsigned flags, spare[3]; };
__attribute__((used, aligned(16))) struct option ob_option_slot = {"OB64OPTIONSLOT1", 0, {0}};
