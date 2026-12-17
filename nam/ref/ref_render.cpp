// Reference renderer: raw float32 mono in -> raw float32 mono out, via NeuralAmpModelerCore
#include <cstdio>
#include <cstdlib>
#include <vector>
#include <iostream>
#include "NAM/dsp.h"
#include "NAM/get_dsp.h"
#include "NAM/slimmable.h"
int main(int argc, char** argv)
{
  if (argc < 5) { std::cerr << "usage: ref_render model.nam slim(0..1|-1) in.f32 out.f32 [block] [prewarm 0/1]\n"; return 1; }
  double slim = atof(argv[2]);
  int block = argc > 5 ? atoi(argv[5]) : 64;
  int prewarm = argc > 6 ? atoi(argv[6]) : 0;
  auto model = nam::get_dsp(std::filesystem::path(argv[1]));
  if (slim >= 0) {
    auto* s = dynamic_cast<nam::SlimmableModel*>(model.get());
    if (!s) { std::cerr << "not slimmable\n"; return 1; }
    s->SetSlimmableSize(slim);
  }
  model->SetPrewarmOnReset(prewarm != 0);
  model->Reset(48000.0, block);
  FILE* fi = fopen(argv[3], "rb"); FILE* fo = fopen(argv[4], "wb");
  std::vector<float> fin(block); std::vector<NAM_SAMPLE> in(block), out(block); std::vector<float> fout(block);
  size_t n;
  while ((n = fread(fin.data(), 4, block, fi)) > 0) {
    for (size_t i = 0; i < n; i++) in[i] = fin[i];
    NAM_SAMPLE* ip = in.data(); NAM_SAMPLE* op = out.data();
    model->process(&ip, &op, (int)n);
    for (size_t i = 0; i < n; i++) fout[i] = (float)out[i];
    fwrite(fout.data(), 4, n, fo);
  }
  fclose(fi); fclose(fo);
  std::cerr << "ok, sample rate " << model->GetExpectedSampleRate() << "\n";
  return 0;
}
