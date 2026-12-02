#include <nova_ui.h>
#include <cassert>
#include <cstring>
#include <cstdio>
#include <initializer_list>
double measure(const char* text,NovaUIFont,void*) { return strlen(text)*10.; }
int main() {
  NovaUIAssembleInput in{};
  in.input="heyiwz";
  in.prop_tree=u8"0oa0\t0\t2\the\t何\x1f\t何意味\x1fq\x1f" "6\x1f" "0\n0a0\t2\t6\tyiwz\t以为\x1f";
  in.num_candidates=1;
  auto* handle=nova_ui_assemble(&in);
  auto* content=nova_ui_content_view(handle);
  assert(content->block_count==2 && !strcmp(content->blocks[0].word.text,u8"何"));
  assert(content->blocks[0].alts[0].cloud && !strcmp(content->blocks[0].alts[0].text,u8"何意味"));
  NovaUIStyle style{};style.font_size=20;
  for(int up:{0,1}) {
    auto* layout=nova_ui_layout_create(content,&style,measure,nullptr,1000,up);
    const auto* view=nova_ui_layout_view(layout);
    bool purple=false,selection=false;
    for(int i=0;i<view->box_count;++i) purple|=view->boxes[i].color==NOVA_COLOR_CLOUD;
    for(int i=0;i<view->hit_count;++i) selection|=view->hits[i].action==NOVA_ACTION_PIN&&view->hits[i].value==1;
    assert(purple && selection);
    nova_ui_layout_free(layout);
  }
  nova_ui_content_free(handle);
  in={};in.input="wouonhik";in.num_candidates=1;
  in.prop_tree=u8"0a0\t0\t4\twouo\t我说\x1f\n0oa0\t4\t6\tnh\t囊\x1f\t你好\x1fs\x1f" "8\x1f" "4\x1f" "wouonihk\n0a0\t6\t8\tik\t炒\x1f";
  handle=nova_ui_assemble(&in);content=nova_ui_content_view(handle);
  assert(content->block_count==3 && content->blocks[0].alt_count==0);
  assert(content->blocks[1].alt_count==1 && !content->blocks[1].alts[0].cloud);
  assert(!strcmp(content->blocks[1].alts[0].text,u8"你好"));
  for (int up:{0,1}) {
    auto* local=nova_ui_layout_create(content,&style,measure,nullptr,1000,up);
    auto* shape=nova_ui_layout_view(local);
    bool selected=false,word=false;
    for(int i=0;i<shape->hit_count;++i) selected|=shape->hits[i].action==NOVA_ACTION_PIN && shape->hits[i].value==1;
    for(int i=0;i<shape->run_count;++i) {
      word|=!strcmp(shape->runs[i].text,u8"你好");
      assert(strcmp(shape->runs[i].text,u8"我说你好"));
    }
    assert(selected && word);nova_ui_layout_free(local);
  }
  nova_ui_content_free(handle);
  // Actual mixed-tree shape: English and Chinese runs have separate chips;
  // internal padding is hidden and raw-caret mapping stays at the fork edge.
  in={};in.input="ngrhwoforVkVyigezijiysma";in.num_candidates=1;
  in.prop_qp_raw="ngrhwoforkyigezijiysma";
  in.prop_qp_map="0,0,2,2,4,4,6,6,8,8,9,9,10,10,12,12,14,14,16,16,18,18,20,20,22";
  in.prop_tree=u8"0a0\t0\t6\tngrhwo\t能让我\x1f\n"
    "0a0\t6\t12\tforVkV\tfork\x1f\n"
    u8"0a0\t12\t16\tyige\t一个\x1f\n"
    u8"0a0\t16\t20\tziji\t自己\x1f\n"
    u8"0a0\t20\t22\tys\t用\x1f\n"
    u8"0a0\t22\t24\tma\t吗\x1f";
  handle=nova_ui_assemble(&in);content=nova_ui_content_view(handle);
  assert(content->block_count==6 && !strcmp(content->blocks[1].word.text,"fork"));
  assert(content->letter_map_count==25 && content->letter_map[12]==10);
  for(int up:{0,1}) {
    auto* mixed=nova_ui_layout_create(content,&style,measure,nullptr,1000,up);
    auto* view=nova_ui_layout_view(mixed);
    bool english=false,chinese=false,hit=false;
    for(int i=0;i<view->run_count;++i) {
      english|=!strcmp(view->runs[i].text,"fork");
      chinese|=!strcmp(view->runs[i].text,u8"自己");
      assert(strcmp(view->runs[i].text,u8"能让我fork一个自己用吗"));
    }
    for(int i=0;i<view->hit_count;++i) hit|=view->hits[i].action==NOVA_ACTION_FOCUS && view->hits[i].value==1;
    assert(english && chinese && hit);nova_ui_layout_free(mixed);
  }
  nova_ui_content_free(handle);
  in={};in.input="Claude";in.preedit="Claude";
  handle=nova_ui_assemble(&in);
  auto* layout=nova_ui_layout_create(nova_ui_content_view(handle),&style,measure,nullptr,1000,0);
  auto* view=nova_ui_layout_view(layout);assert(view->width>30&&view->height>10);
  bool text=false;for(int i=0;i<view->run_count;++i) text|=!strcmp(view->runs[i].text,"Claude");
  assert(text);nova_ui_layout_free(layout);nova_ui_content_free(handle);
  puts("PASS cloud color, mixed word blocks/raw mapping/click, local correction, upward/downward and uppercase rendering");
}
