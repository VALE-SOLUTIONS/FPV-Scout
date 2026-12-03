from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]

@unittest.skipUnless(shutil.which('cc'), 'Host C compiler unavailable')
class RxControls(unittest.TestCase):
    def compile_run(self, source, flags=()):
        with tempfile.TemporaryDirectory() as tmp:
            path=Path(tmp)/'check.c';path.write_text(source)
            exe=Path(tmp)/'check'
            subprocess.run(['cc','-std=c11','-I'+str(ROOT/'main/common'),*flags,str(path),'-o',str(exe)],check=True)
            subprocess.run([str(exe)],check=True)

    def test_c5_bandwidth_curve_and_interpolation(self):
        self.compile_run(r'''
#include <assert.h>
#include "rx_bandwidth.h"
int main(void) {
 assert(rx_bandwidth_dcap(0)==0);
 assert(rx_bandwidth_dcap(RX_BANDWIDTH_MAX)==0);
 assert(rx_bandwidth_dcap(RX_BANDWIDTH_MIN)==60);
 for(unsigned mhz=RX_BANDWIDTH_MIN+1;mhz<=RX_BANDWIDTH_MAX;mhz++)
   if(rx_bandwidth_phy_mode(mhz)==rx_bandwidth_phy_mode(mhz-1))assert(rx_bandwidth_dcap(mhz)<=rx_bandwidth_dcap(mhz-1));
 assert(RX_BANDWIDTH_MIN==11 && RX_BANDWIDTH_MAX==48);
 assert(rx_bandwidth_dcap(20)==12);assert(rx_bandwidth_dcap(16)==24);
 assert(rx_bandwidth_dcap(19)==14);assert(rx_bandwidth_dcap(12)==48);
 assert(rx_bandwidth_phy_mode(0)==1 && rx_bandwidth_phy_mode(48)==1);
 assert(rx_bandwidth_phy_mode(23)==0 && rx_bandwidth_phy_mode(24)==1);
 assert(rx_bandwidth_dcap(24)==52 && rx_bandwidth_dcap(34)==24);
 assert(rx_bandwidth_dcap(40)==12 && rx_bandwidth_dcap(48)==0);
 return 0;
}
''')


if __name__ == '__main__':
    unittest.main()
