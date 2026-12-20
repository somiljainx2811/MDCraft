#include "notes/dock.h"
#include <cstdio>
using namespace nt::notes;
static int fails=0;
#define CHECK(c) do{ if(!(c)){ std::printf("FAIL line %d: %s\n",__LINE__,#c); ++fails; } }while(0)
static int leaves(Dock& d){ int n=0; d.ForEachLeaf([&](DockNode&){++n;}); return n; }
int main(){
  Dock d;
  int files = d.Open(PanelKind::Files);
  DockNode* right = d.Split(d.root(), Side::Right);
  CHECK(leaves(d)==2 && right);
  d.Focus(right);
  int a = d.Open(PanelKind::Note, "a.md");
  int b = d.Open(PanelKind::Note, "dir/b.md");
  CHECK(d.LeafOf(a)==right && d.LeafOf(b)==right && right->active==b);
  CHECK(d.Open(PanelKind::Note, "a.md")==a && right->active==a);       // re-open focuses, no duplicate
  CHECK(d.PanelCount()==3);
  d.Move(b, right, Side::Bottom);
  CHECK(leaves(d)==3 && d.LeafOf(a)!=d.LeafOf(b));
  d.Move(b, d.LeafOf(files), Side::Center);
  CHECK(leaves(d)==2 && d.LeafOf(b)==d.LeafOf(files));
  auto j = d.Save(); Dock e; CHECK(e.Load(j)); CHECK(leaves(e)==2 && e.PanelCount()==3);
  CHECK(e.FindPanel(PanelKind::Note,"dir/b.md")!=0 && e.FindPanel(PanelKind::Files)!=0);
  e.RenamePath("a.md","c.md"); CHECK(e.FindPanel(PanelKind::Note,"c.md")!=0 && e.FindPanel(PanelKind::Note,"a.md")==0);
  e.ClosePath("c.md"); CHECK(leaves(e)==1);
  e.ClosePath("dir/b.md"); e.Close(e.FindPanel(PanelKind::Files));
  CHECK(leaves(e)==1 && e.PanelCount()==0 && e.root()->leaf);
  Dock f; int x = f.Open(PanelKind::Files); f.Move(x, f.root(), Side::Left); CHECK(leaves(f)==1);
  Dock g; int p1=g.Open(PanelKind::Files), p2=g.Open(PanelKind::Note,"x.md"), p3=g.Open(PanelKind::Note,"y.md");
  g.Move(p3, g.root(), Side::Center, 0); CHECK(g.root()->tabs[0]==p3 && g.root()->tabs.size()==3); (void)p1;(void)p2;
  Dock h; CHECK(!h.Load(nlohmann::json::parse("{\"root\":{\"leaf\":false}}"))); CHECK(leaves(h)==1);
  CHECK(!h.Load(nlohmann::json::parse("[1,2]")));
  std::printf("%s\n", fails? "FAILED":"dock: all passed"); return fails;
}
