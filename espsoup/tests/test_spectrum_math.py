"""Numeric regression checks for the sliced FFT and wire power conversion."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]

class SpectrumMath(unittest.TestCase):
    @unittest.skipUnless(shutil.which('cc'), 'Host C compiler unavailable')
    def test_dc_tracker_preserves_changes_and_bounds_hann_correction(self):
        source = r'''
#include "spectrum_dc.h"
#include <assert.h>
#include <string.h>
unsigned spectrum_dc_mode=1;
int main(void) {
 for(unsigned n=256;n<=2048;n*=2) {
  spectrum_dc_t dc={0};int16_t x[4096]={0};
  x[0]=1000;x[1]=-800;x[n]=-500;x[n+1]=400;x[2*n-2]=-500;x[2*n-1]=400;
  spectrum_dc_apply(&dc,x,n);
  for(unsigned j=0;j<2*n;j++)assert(x[j]==0);
  x[0]=2000;x[1]=-1600;x[8]=1234;x[9]=-2345;
  spectrum_dc_apply(&dc,x,n);
  assert(x[0]>900 && x[1]<-700);assert(x[8]==1234 && x[9]==-2345);
  for(unsigned k=0;k<1024;k++){memset(x,0,sizeof(x));x[0]=2000;x[1]=-1600;spectrum_dc_apply(&dc,x,n);}
  assert(x[0]>=-1 && x[0]<=1);assert(x[1]>=-1 && x[1]<=1);
  spectrum_dc_mode=0;memset(x,0,sizeof(x));x[0]=32767;x[1]=-32768;x[n]=32767;x[n+1]=-32768;
  spectrum_dc_apply(&dc,x,n);assert(x[0]==0 && x[1]==0);assert(x[n]==32767 && x[n+1]==-32768);
  spectrum_dc_mode=1;
 }
}
'''
        with tempfile.TemporaryDirectory() as tmp:
            src=Path(tmp)/'dc.c';src.write_text(source)
            exe=Path(tmp)/'dc'
            subprocess.run(['cc','-std=c11','-O2','-fsanitize=undefined','-I'+str(ROOT/'main/common'),str(src),'-o',str(exe)],check=True)
            subprocess.run([str(exe)],check=True)
