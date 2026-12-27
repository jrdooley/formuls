// Minimal offline harness: ./bin sr seconds key=value ... > out.f32 ; prints ns/sample to stderr
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <chrono>
#include <vector>
#include <string>
#include "faust/gui/MapUI.h"
#include "faust/gui/meta.h"
#include "faust/dsp/dsp.h"
<<includeIntrinsic>>
<<includeclass>>
int main(int argc, char** argv) {
  int sr = atoi(argv[1]); double secs = atof(argv[2]);
  mydsp d; d.init(sr); MapUI ui; d.buildUserInterface(&ui);
  for (int a = 3; a < argc; a++) { char* eq = strchr(argv[a], '='); *eq = 0;
    bool ok=false; for (int i=0;i<ui.getParamsCount();i++){ std::string p=ui.getParamAddress(i);
      if (p.substr(p.rfind('/')+1)==argv[a]) { ui.setParamValue(p, atof(eq+1)); ok=true; } }
    if(!ok){fprintf(stderr,"no param %s\n",argv[a]);return 1;} }
  const int B = 256; long N = (long)(secs * sr);
  int ni = d.getNumInputs(), no = d.getNumOutputs();
  std::vector<std::vector<float>> ib(ni, std::vector<float>(B,0)), ob(no, std::vector<float>(B));
  std::vector<float*> ip(ni), op(no); for(int i=0;i<ni;i++) ip[i]=ib[i].data(); for(int i=0;i<no;i++) op[i]=ob[i].data();
  std::vector<float> out; out.reserve(N);
  auto t0 = std::chrono::steady_clock::now();
  for (long n = 0; n < N; n += B) { d.compute(B, ip.data(), op.data()); out.insert(out.end(), ob[0].begin(), ob[0].end()); }
  double ns = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now()-t0).count();
  fprintf(stderr, "ns/sample %.1f\n", ns / N);
  fwrite(out.data(), sizeof(float), N, stdout);
}
