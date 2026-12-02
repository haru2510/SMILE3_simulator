#include <iostream>
#include <cmath>
#include "Garfield/MediumMagboltz.hh"
#include "Garfield/FundamentalConstants.hh"

using namespace Garfield;

int main() {
    constexpr double hPaToTorr = 760. / 1013.25;  // 1 atm = 1013.25 hPa = 760 Torr
    const double pressure = 1963 * hPaToTorr;  // 
    const double temperature = 303.15;                 // K

    MediumMagboltz gas;
    // Ar:CF4:iC4H10 = 95:3:2  (T2K gas, as used by SMILE_tool_box)
    gas.SetComposition("ar", 95., "cf4", 3., "ic4h10", 2.);
    gas.SetTemperature(temperature);
    gas.SetPressure(pressure);

    // Small field grid bracketing 145 V/cm.
    const size_t nE = 5;
    const double emin = 100.;
    const double emax = 300.;
    constexpr bool useLog = false;
    gas.SetFieldGrid(emin, emax, nE, useLog);

    const int ncoll = 10;  // x10^7 collisions per field point
    gas.GenerateGasTable(ncoll);
    gas.WriteGasFile("t2kgas_2atm.gas");

    double vx, vy, vz;
    gas.ElectronVelocity(0., 0., -145., 0., 0., 0., vx, vy, vz);
    double dl, dt;
    gas.ElectronDiffusion(0., 0., -145., 0., 0., 0., dl, dt);

    double vd = std::sqrt(vx * vx + vy * vy + vz * vz);  // cm/ns
    std::cout << "=== Result at E = 145 V/cm, 2 atm, ArCF4isoC4H10 95:3:2 ===\n";
    std::cout << "Drift velocity   = " << vd * 1e4 << " um/ns" << std::endl;
    std::cout << "Long. diffusion  = " << dl * 10. << " mm/sqrt(cm)" << std::endl;
    std::cout << "Trans. diffusion = " << dt * 10. << " mm/sqrt(cm)" << std::endl;
    return 0;
}
