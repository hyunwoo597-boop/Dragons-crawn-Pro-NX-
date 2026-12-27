// Switch settings artwork. All geometry scales with the menu font.
constexpr ImU32 kMenuGold = IM_COL32(235, 195, 121, 255);
constexpr ImU32 kMenuIvory = IM_COL32(248, 230, 191, 255);
constexpr ImU32 kMenuRule = IM_COL32(183, 136, 70, 125);

void MenuDiamond(ImDrawList* dl, ImVec2 p, float r) {
    dl->AddQuad({p.x-r,p.y}, {p.x,p.y-r}, {p.x+r,p.y}, {p.x,p.y+r}, kMenuGold, 1.2f);
}

void MenuPlate(ImDrawList* dl, ImVec2 a, ImVec2 b) {
    const float mid = (a.y + b.y) * 0.5f;
    const float cut = std::min((b.y-a.y)*0.35f, (b.x-a.x)*0.12f);
    ImVec2 points[] = {{a.x,mid},{a.x+cut,a.y},{b.x-cut,a.y},{b.x,mid},{b.x-cut,b.y},{a.x+cut,b.y}};
    dl->AddConvexPolyFilled(points, 6, IM_COL32(106, 73, 30, 200));
    for (int i = 0; i < 6; ++i) {
        dl->AddLine(points[i], points[(i+1)%6], IM_COL32(194, 128, 48, 100), 3.5f);
        dl->AddLine(points[i], points[(i+1)%6], kMenuGold, 1.1f);
    }
    MenuDiamond(dl, {a.x+cut*0.48f,mid}, cut*0.27f);
    MenuDiamond(dl, {b.x-cut*0.48f,mid}, cut*0.27f);
}

enum class MenuIcon { Screen, Frames, Counter, Mic, Globe, Pad, Message, Person, Scroll, Crystal, Arrow, System };

MenuIcon IconForRow(const RowRef& row) {
    using DcpOptions::Id;
    if (row.kind == Kind::Setting) {
        switch (DcpOptions::kSettings[row.index].id) {
        case Id::RenderResolution: return MenuIcon::Screen;
        case Id::FrameRate: return MenuIcon::Frames;
        case Id::FrameCounter: return MenuIcon::Counter;
        case Id::ControllerRumble: return MenuIcon::Pad;
        default: break;
        }
    }
    if (row.kind == Kind::NxSetting) {
        std::string_view key = DcpOptions::kNxSettings[row.index].env_key;
        if (key == "VOICE" || key == "VOICE_PTT") return MenuIcon::Mic;
        if (key == "CHAT") return MenuIcon::Message;
        if (key == "CROSSPLAY") return MenuIcon::Globe;
    }
    switch (row.kind) {
    case Kind::Online: return state.page == Page::Friends ? MenuIcon::Person : MenuIcon::Globe;
    case Kind::MultiplayerRoom:
    case Kind::Chat: return MenuIcon::Message;
    case Kind::RoomPin: return MenuIcon::Globe;
    case Kind::Credits: case Kind::LogShare: case Kind::DeleteLogs: case Kind::Manual: return MenuIcon::Scroll;
    case Kind::Update: case Kind::Restart: return MenuIcon::Arrow;
    case Kind::Prompts: return MenuIcon::Pad;
    case Kind::ModPack: case Kind::RuneChart: return MenuIcon::Crystal;
    case Kind::UiLanguage: case Kind::GameLanguage: return MenuIcon::Globe;
    default: break;
    }
    const Page page = state.page==Page::Settings ? SettingsSection() : state.page;
    if (page == Page::Controls) return MenuIcon::Pad;
    if (page == Page::Gameplay) return MenuIcon::Crystal;
    return MenuIcon::System;
}

void DrawMenuIcon(ImDrawList* dl, MenuIcon icon, ImVec2 c, float r) {
    const float w = std::max(1.15f, r*0.14f);
    const auto p = [&](float x, float y) { return ImVec2(c.x+x*r, c.y+y*r); };
    const auto line = [&](float x, float y, float u, float v) { dl->AddLine(p(x,y),p(u,v),kMenuGold,w); };
    const auto box = [&](float x, float y, float u, float v, float rounding) {
        dl->AddRect(p(x,y), p(u,v), kMenuGold, rounding*r, 0, w);
    };
    const auto circle = [&](float x, float y, float radius) { dl->AddCircle(p(x,y),radius*r,kMenuGold,20,w); };
    switch (icon) {
    case MenuIcon::Screen:
        box(-0.95f,-0.68f,0.95f,0.5f,0.1f); line(0,0.5f,0,0.83f); line(-0.55f,0.85f,0.55f,0.85f); break;
    case MenuIcon::Frames:
        box(-0.88f,-0.35f,0.55f,0.76f,0.08f); line(-0.53f,-0.65f,0.86f,-0.65f);
        line(0.86f,-0.65f,0.86f,0.47f); break;
    case MenuIcon::Counter:
        box(-0.95f,-0.72f,0.95f,0.72f,0.12f);
        line(-0.5f,0.35f,-0.5f,0.04f); line(0,0.35f,0,-0.26f); line(0.5f,0.35f,0.5f,-0.47f); break;
    case MenuIcon::Mic:
        box(-0.32f,-0.9f,0.32f,0.28f,0.32f);
        dl->AddBezierCubic(p(-0.62f,-0.03f),p(-0.64f,0.8f),p(0.64f,0.8f),p(0.62f,-0.03f),kMenuGold,w);
        line(0,0.55f,0,0.89f); line(-0.39f,0.89f,0.39f,0.89f); break;
    case MenuIcon::Globe:
        circle(0,0,0.91f);
        for (float side : {-1.0f,1.0f})
            dl->AddBezierCubic(p(0,-0.89f),p(side*0.64f,-0.45f),p(side*0.64f,0.45f),p(0,0.89f),kMenuGold,w);
        line(-0.81f,-0.28f,0.81f,-0.28f); line(-0.81f,0.28f,0.81f,0.28f); break;
    case MenuIcon::Pad:
        box(-0.98f,-0.56f,0.98f,0.58f,0.38f); line(-0.72f,0,-0.24f,0); line(-0.48f,-0.24f,-0.48f,0.24f);
        dl->AddCircleFilled(p(0.43f,0.14f),0.13f*r,kMenuGold); dl->AddCircleFilled(p(0.68f,-0.14f),0.13f*r,kMenuGold); break;
    case MenuIcon::Message:
        box(-0.9f,-0.64f,0.9f,0.49f,0.18f); line(-0.55f,0.49f,-0.55f,0.88f); line(-0.55f,0.88f,-0.08f,0.49f); break;
    case MenuIcon::Person:
        circle(0,-0.48f,0.38f); dl->AddBezierCubic(p(-0.85f,0.82f),p(-0.72f,-0.02f),p(0.72f,-0.02f),p(0.85f,0.82f),kMenuGold,w); break;
    case MenuIcon::Scroll:
        box(-0.62f,-0.86f,0.62f,0.86f,0.1f); line(-0.33f,-0.27f,0.34f,-0.27f); line(-0.33f,0.2f,0.22f,0.2f); break;
    case MenuIcon::Crystal:
        MenuDiamond(dl,c,r*0.94f); MenuDiamond(dl,c,r*0.42f); break;
    case MenuIcon::Arrow:
        line(0,-0.87f,0,0.32f); line(-0.46f,-0.06f,0,0.4f); line(0,0.4f,0.46f,-0.06f);
        line(-0.76f,0.74f,0.76f,0.74f); break;
    case MenuIcon::System:
        for (int i=0; i<3; ++i) {
            const float y=(i-1)*0.57f, x=i==1 ? 0.4f : -0.3f;
            line(-0.84f,y,x-0.16f,y); line(x+0.16f,y,0.84f,y); circle(x,y,0.16f);
        }
        break;
    }
}

void DrawGoldTabs(const DcpOptions::PageList& pages, int active, float em, bool nested=false) {
    const ImVec2 start = ImGui::GetCursorScreenPos();
    const float width = ImGui::GetContentRegionAvail().x;
    const size_t count = nested ? size_t(SectionCount()) : pages.count;
    const float tab = width / float(count);
    const float height = ImGui::GetTextLineHeight();
    auto* dl = ImGui::GetWindowDrawList();
    for (size_t i=0; i<count; ++i) {
        const ImVec2 a(start.x+tab*float(i),start.y), b(a.x+tab,start.y+height);
        ImGui::SetCursorScreenPos(a);
        ImGui::PushID(int(i));
        if (ImGui::InvisibleButton("##tab", {tab,height})) {
            if (nested) SelectSection(int(i));
            else SelectPage(pages.pages[i]);
        }
        ImGui::PopID();
        const char* name = nested && state.page==Page::Friends ? dcp::Tr(friend_tabs[i])
            : dcp::Tr(DcpOptions::PageName(nested ? DcpOptions::kSettingsTabs[i] : pages.pages[i]));
        if (int(i)==active) MenuPlate(dl, {a.x+1,a.y-1},{b.x-1,b.y+1});
        else if (i) dl->AddLine({a.x,a.y+height*0.24f},{a.x,b.y-height*0.24f},kMenuRule);
        if (nested && int(i)==active) {
            dl->AddText({a.x+em,a.y},kMenuGold,kArrowLeft);
            dl->AddText({b.x-em*1.6f,a.y},kMenuGold,kArrowRight);
        }
        const ImVec2 size = ImGui::CalcTextSize(name);
        const float scale = std::min(1.0f, (tab-em*0.55f)/std::max(size.x,1.0f));
        dl->AddText(ImGui::GetFont(), ImGui::GetFontSize()*scale,
                    {a.x+(tab-size.x*scale)*0.5f,a.y+(height-size.y*scale)*0.5f},kMenuIvory,name);
    }
}

void DrawSectionTabs(float em) {
    ImGui::PushID(state.page==Page::Friends ? "friend_sections" : "settings_sections");
    DrawGoldTabs({},SectionIndex(),em,true);
    ImGui::PopID();
}

// A filled Switch face button with a vector A, independent of the active language and font.
void DrawAButton(ImDrawList* draw, ImVec2 center, float radius, ImU32 fill) {
    const ImU32 ink = IM_COL32(35, 24, 19, 255);
    const float stroke = std::max(1.1f, radius * 0.17f);
    draw->AddCircleFilled(center, radius, fill, 24);
    const ImVec2 apex(center.x, center.y - radius * 0.49f);
    const float base = center.y + radius * 0.45f;
    draw->AddLine({center.x - radius * 0.38f, base}, apex, ink, stroke);
    draw->AddLine(apex, {center.x + radius * 0.38f, base}, ink, stroke);
    const float bar = center.y + radius * 0.13f;
    draw->AddLine({center.x - radius * 0.24f, bar}, {center.x + radius * 0.24f, bar}, ink, stroke);
}

// The illustrated footer has 560 design pixels inside the gold frame.
void DrawSectionFooter(ImDrawList* dl, ImVec2 center, float scale) {
    const bool ko = std::string_view(dcp::Tr("Change")) == "변경";
    const bool ja = !ko && std::string_view(dcp::Tr("Change")) != "Change";
    const auto at = [&](float x, float y = 0.f) {
        return ImVec2(center.x + x*scale, center.y + y*scale);
    };
    const ImU32 ink = IM_COL32(35,24,19,255);
    auto* font = ImGui::GetFont();
    const auto label = [&](float x, const char* text, float width, ImU32 color, float size = 23.f) {
        float px = size*scale;
        const float extent = font->CalcTextSizeA(px,FLT_MAX,0.f,text).x;
        if (extent > width*scale) px *= width*scale/extent;
        const ImVec2 dim = font->CalcTextSizeA(px,FLT_MAX,0.f,text);
        dl->AddText(font,px,{center.x+x*scale-dim.x*.5f,center.y-dim.y*.5f},color,text);
    };
    for (float x : {-163.f,-51.f,140.f})
        dl->AddLine(at(x,-12),at(x,12),IM_COL32(187,143,87,200),scale);
    DrawAButton(dl,at(-253),14*scale,kMenuGold);
    label(-205,ko ? "선택" : ja ? "選択" : "Select",62,kMenuIvory);
    dl->AddCircleFilled(at(-136),14*scale,kMenuGold,24);
    label(-136,"B",18,ink,20);
    label(-90,ko ? "닫기" : ja ? "閉じる" : "Close",60,kMenuIvory);
    for (float x : {-22.f,23.f})
        dl->AddRectFilled(at(x-14,-11),at(x+14,11),kMenuGold,4*scale);
    label(-22,"L",18,ink,19);
    label(23,"R",18,ink,19);
    dl->AddLine(at(-3,9),at(4,-9),kMenuIvory,2*scale);
    label(87,ko ? "상위 탭" : ja ? "親タブ" : "Main tabs",86,kMenuIvory);
    dl->AddTriangleFilled(at(157),at(170,-10),at(170,10),kMenuGold);
    dl->AddTriangleFilled(at(179,-10),at(192),at(179,10),kMenuGold);
    label(237,ko ? "하위 탭" : ja ? "子タブ" : "Subtabs",78,kMenuIvory);
}

// Registered friends: A writes a note (only to a friend who is online), X removes. Laid out by measured width and made
// smaller together when a language needs more than the frame holds.
void DrawFriendFooter(ImDrawList* dl, ImVec2 center, float scale, bool note) {
    constexpr float kRoom = 556.f, kFont = 23.f, kRadius = 14.f, kKeyGap = 7.f, kHalfGap = 9.f, kPair = 62.f;
    struct Part { char key; const char* text; }; // '<': the left and right arrows, 'L': the L / R pair
    const Part all[] = {{'A',NxUiText("쪽지 보내기","Send note","メッセージ")},
                        {'X',NxUiText("친구 삭제","Remove","削除")},
                        {'B',NxUiText("닫기","Close","閉じる")},
                        {'L',NxUiText("상위 탭","Main tabs","親タブ")},
                        {'<',NxUiText("하위 탭","Subtabs","子タブ")}};
    const Part* parts = note ? all : all+1;
    const int count = note ? 5 : 4;
    auto* font = ImGui::GetFont();
    const auto key_width = [&](char key) { return key=='L' ? kPair : key=='<' ? 32.f : kRadius*2.f; };
    const auto text_width = [&](const char* text, float px) { return font->CalcTextSizeA(px,FLT_MAX,0.f,text).x; };
    float total = 2.f*kHalfGap*float(count-1);
    for (int i=0;i<count;++i) total += key_width(parts[i].key)+kKeyGap+text_width(parts[i].text,kFont*scale)/scale;
    const float k = scale*std::min(1.f,kRoom/total);
    float x = center.x-total*k*.5f;
    const ImU32 ink = IM_COL32(35,24,19,255);
    const auto letter = [&](float cx, const char* text, float px) {
        const ImVec2 dim = font->CalcTextSizeA(px*k,FLT_MAX,0.f,text);
        dl->AddText(font,px*k,{cx-dim.x*.5f,center.y-dim.y*.5f},ink,text);
    };
    for (int i=0;i<count;++i) {
        if (i) {
            x += kHalfGap*k;
            dl->AddLine({x,center.y-12*k},{x,center.y+12*k},IM_COL32(187,143,87,200),std::max(1.f,k));
            x += kHalfGap*k;
        }
        const char key = parts[i].key;
        if (key=='L') {
            for (int side=0;side<2;++side) {
                const float cx = x+(side ? kPair-13.f : 13.f)*k;
                dl->AddRectFilled({cx-13*k,center.y-11*k},{cx+13*k,center.y+11*k},kMenuGold,4*k);
                letter(cx,side ? "R" : "L",19);
            }
            dl->AddLine({x+(kPair*.5f-3)*k,center.y+9*k},{x+(kPair*.5f+3)*k,center.y-9*k},kMenuIvory,2*k);
        } else if (key=='<') {
            dl->AddTriangleFilled({x,center.y},{x+13*k,center.y-10*k},{x+13*k,center.y+10*k},kMenuGold);
            dl->AddTriangleFilled({x+19*k,center.y-10*k},{x+32*k,center.y},{x+19*k,center.y+10*k},kMenuGold);
        } else {
            const ImVec2 at(x+kRadius*k,center.y);
            if (key=='A') DrawAButton(dl,at,kRadius*k,kMenuGold);
            else {
                dl->AddCircleFilled(at,kRadius*k,kMenuGold,24);
                const char text[2]={key,0};
                letter(at.x,text,20);
            }
        }
        x += (key_width(key)+kKeyGap)*k;
        const ImVec2 dim = font->CalcTextSizeA(kFont*k,FLT_MAX,0.f,parts[i].text);
        dl->AddText(font,kFont*k,{x,center.y-dim.y*.5f},kMenuIvory,parts[i].text);
        x += dim.x;
    }
}

void DrawLocalizedMainFooter(ImDrawList* dl, ImVec2 center, float scale) {
    auto* font=ImGui::GetFont();
    const auto at=[&](float x,float y=0.f){return ImVec2(center.x+x*scale,center.y+y*scale);};
    const auto label=[&](float x,const char* text,float width,ImU32 color=kMenuIvory,float px=22.f){
        px*=scale; const float w=font->CalcTextSizeA(px,FLT_MAX,0.f,text).x;
        px*=std::min(1.f,width*scale/std::max(1.f,w));
        const auto dim=font->CalcTextSizeA(px,FLT_MAX,0.f,text);
        dl->AddText(font,px,{at(x).x-dim.x*.5f,center.y-dim.y*.5f},color,text);
    };
    for(float x:{-141.f,10.f,151.f}) dl->AddLine(at(x,-12),at(x,12),kMenuRule,scale);
    DrawAButton(dl,at(-259),13*scale,kMenuGold);
    label(-200,NxUiText("선택","Select","選択"),82);
    for(float x:{-115.f,-80.f}) dl->AddRectFilled(at(x-13,-11),at(x+13,11),kMenuGold,4*scale);
    label(-115,"L",20,IM_COL32(35,24,19,255),19); label(-80,"R",20,IM_COL32(35,24,19,255),19);
    label(-30,NxUiText("탭 전환","Tabs","タブ切替"),75);
    for(const ImVec2 p:{ImVec2(0,-8),ImVec2(0,8),ImVec2(-8,0),ImVec2(8,0)})
        dl->AddCircleFilled(at(35+p.x,p.y),4*scale,kMenuGold,12);
    label(101,NxUiText("항목 선택","Navigate","項目選択"),90);
    dl->AddCircleFilled(at(180),13*scale,kMenuGold,24);
    label(180,"B",18,IM_COL32(35,24,19,255),19);
    label(237,NxUiText("닫기","Close","閉じる"),76);
}

void DrawGoldFooter(float line) {
    if (HasSections(state.page)) {
        auto* draw = ImGui::GetWindowDrawList();
        const ImVec2 pos = ImGui::GetCursorScreenPos();
        const float width = ImGui::GetContentRegionAvail().x;
        const std::string remove = footer_remove ? std::string("X  ") + dcp::Tr("Remove") : "";
        const float extra = footer_remove ? ImGui::CalcTextSize(remove.c_str()).x + 20.f : 0.f;
        const float scale = std::min(line/32.f,std::max(1.f,width-extra)/560.f);
        DrawSectionFooter(draw,{pos.x+(width-extra)*.5f,pos.y+line*.5f},scale);
        if (footer_remove)
            draw->AddText({pos.x+width-extra+20.f,pos.y+(line-ImGui::GetFontSize())*.5f},kMenuIvory,remove.c_str());
        ImGui::Dummy({0,line});
        return;
    }
    const float em = ImGui::GetFontSize();
    const bool ko = std::string_view(dcp::Tr("Change")) == "변경";
    const bool ja = !ko && std::string_view(dcp::Tr("Change")) != "Change";
    struct Hint { const char* keys; std::string text; };
    const Hint items[] = {{"",ko ? "항목 선택" : ja ? "項目選択" : "Select"},
                          {"LR",ko ? "탭 전환" : ja ? "タブ切替" : "Tabs"}, {"A",dcp::Tr("Change")},
                          {"X",dcp::Tr("Remove")}, {"B",ko ? "닫기" : ja ? "閉じる" : "Close"}};
    const auto keyCount = [](const Hint& hint) { return std::max<size_t>(1,std::strlen(hint.keys)); };
    const float width = ImGui::GetContentRegionAvail().x, gap=em*0.85f, keyWidth=em*1.22f;
    float total=-gap;
    for (const Hint& h : items) {
        if (*h.keys=='X' && !footer_remove) continue;
        total+=keyWidth*keyCount(h)+em*0.24f+ImGui::CalcTextSize(h.text.c_str()).x+gap;
    }
    const ImVec2 start=ImGui::GetCursorScreenPos();
    float x=start.x+std::max(0.0f,(width-total)*0.5f);
    auto* dl=ImGui::GetWindowDrawList();
    for (const Hint& h : items) {
        if (*h.keys=='X' && !footer_remove) continue;
        for (size_t i=0; i<keyCount(h); ++i) {
            const ImVec2 at(x+keyWidth*0.45f,start.y+em*0.52f);
            const char ch=h.keys[i];
            if (!ch) {
                for (ImVec2 offset : {ImVec2(0,-0.27f),ImVec2(0,0.27f),ImVec2(-0.28f,0),ImVec2(0.28f,0)})
                    dl->AddCircleFilled({at.x+offset.x*em,at.y+offset.y*em},em*0.16f,kMenuGold,10);
            } else if (ch=='A') {
                DrawAButton(dl, at, em*0.48f, kMenuGold);
            } else {
                if (ch=='L' || ch=='R') dl->AddRectFilled({at.x-em*0.51f,at.y-em*0.4f},{at.x+em*0.51f,at.y+em*0.4f},kMenuGold,em*0.12f);
                else dl->AddCircleFilled(at,em*0.48f,kMenuGold,20);
                char key[2]={ch,0};
                const ImVec2 size=ImGui::CalcTextSize(key);
                dl->AddText(ImGui::GetFont(),em*0.8f,{at.x-size.x*0.4f,at.y-size.y*0.4f},IM_COL32(35,24,19,255),key);
            }
            x+=keyWidth;
        }
        x+=em*0.24f;
        dl->AddText({x,start.y},kMenuIvory,h.text.c_str());
        x+=ImGui::CalcTextSize(h.text.c_str()).x+gap;
    }
    ImGui::Dummy({0,line});
}
