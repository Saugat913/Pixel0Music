#include "src/model/taste.hpp"
#include <filesystem>
#include <iostream>
#include <random>
#include <stdexcept>
using namespace aeri;
#define CHECK(x) do { if (!(x)) throw std::runtime_error(#x); } while(false)
int main() {
    ListeningClock c;
    CHECK(!c.skipped());
    CHECK(!c.advance(1,100,false) && !c.skipped());
    CHECK(!c.advance(100,100,true) && !c.skipped());
    CHECK(!c.advance(1,100,true) && c.skipped());
    for (int i=1;i<10;i++) c.advance(1,100,true);
    CHECK(c.stage==1 && !c.skipped());
    for (int i=10;i<50;i++) c.advance(1,100,true);
    CHECK(c.stage==3);
    for (int i=50;i<90;i++) c.advance(1,100,true);
    CHECK(c.stage==5 && !c.advance(1,100,true));
    Track a{.id="a",.title="A",.artist="X"};
    Track b{.id="b",.title="B",.artist="X"};
    Track d{.id="d",.title="Nepali pop",.artist="Y"};
    Taste t;
    auto rank=[&](){return t.rank({a,b,d,a,{}},{},{},{},1000);};
    CHECK(rank().size()==3 && rank()[1].id=="d");
    t.languages.insert("nepali");
    CHECK(rank()[0].id=="d");
    t.languages.clear();
    CHECK(t.rank({a,d},{d},{},{},1000)[0].id=="d");
    t.discovery=2;
    CHECK(t.rank({a,d},{d},{},{},1000)[0].id=="a");
    t.discovery=1;
    t.record(a,-3,995);
    CHECK(rank().back().id=="a");
    t.record(b,5,996);
    CHECK(t.rank({b,a,d},{},{},{},1000,&b).size()==2);
    t.hidden.insert("b");
    t.blocked.insert("Y");
    CHECK(rank().size()==1 && rank()[0].id=="a");
    t.learn=false;
    t.record(d,5,998);
    CHECK(t.events.size()==2);
    auto dir=std::filesystem::temp_directory_path()/("music-test-"+std::to_string(std::random_device{}()));
    CHECK(std::filesystem::create_directory(dir));
    t.path=(dir/"profile").string();
    CHECK(t.save());
    Taste restored;
    restored.load(t.path);
    CHECK(!restored.learn && restored.events.size()==2 && !restored.allows(d) && !restored.allows(b));
    restored.learn=true;
    for(int i=0;i<400;++i) restored.record(a,3,i);
    CHECK(restored.events.size()==300 && restored.events.front().time==100);
    std::filesystem::remove_all(dir);
    std::cout<<"Listening and ranking checks passed\n";
}
