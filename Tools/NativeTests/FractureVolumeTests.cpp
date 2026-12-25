#include "../../FractureVolume.h"
#include <cstdio>
#include <cstdlib>
using namespace Fracture;

static void Check(bool ok,const char* what) {
    if(!ok) {std::fprintf(stderr,"FAIL %s\n",what);std::exit(1);}
}
static double Measure(const std::vector<Box>& boxes) {
    double volume=0;
    for (size_t i=0;i<boxes.size();++i) {
        const auto b=boxes[i];Check(b.Valid(),"valid extent");
        for(size_t j=0;j<i;++j)Check(!b.Intersects(boxes[j]),"disjoint partition");
        const auto s=b.Span();volume+=double(s.x)*s.y*s.z;
    }
    return volume;
}
int main() {
    Brick b;
    Check(!b.Reset({{},{1,1,0}},.4f),"no sheet");
    Check(!b.Reset({{},{1e9f,1e9f,1e9f}},.4f),"brick limit");
    Check(b.Reset({{-24,0,-2},{24,6,2}},.4f),"wall");
    const auto base=[](Box a){return a.lo.y==0;};
    Check(!b.Apply({{7,8,4},{1,1,1}},base).Changed(),"miss");
    const Carve cut{{7,1,0},{2.25f,2.85f,3.7f},57};
    const auto first=b.Apply(cut,base);
    Check(first.cut>0&&!b.Occupied({7,1,0})&&b.Occupied({7,5,0}),"centred opening");
    Check(!b.Apply(cut,base).Changed()&&b.Revision()==1,"repeat same event");
    Check(b.Apply({{9,1.5f,-.15f},cut.radii,96},base).Changed(),"extend");
    std::vector<Box> keep,gone;
    b.Boxes(true,keep);b.Boxes(false,gone);
    Check(std::abs(Measure(keep)+Measure(gone)-48.*6.*4.)<.001,"conservation");
    for(auto a:keep)for(auto c:gone)Check(!a.Intersects(c),"no ghost collision");
    Brick column;Check(column.Reset({{0,0,0},{2,8,2}},.25f),"new solid");
    auto result=column.Apply({{1,3,1},{2,.45f,2},30},base);
    Check(result.detached>0&&!column.Occupied({1,7,1})&&column.Occupied({1,1,1}),"unsupported drop");
    std::printf("Volume pass: edit=%u merged=%zu air=%zu detached=%u\n",first.cut,keep.size(),gone.size(),result.detached);
}
