// NIST標準材質一覧から特定キーワードを含むものを検索する小道具。
#include "G4NistManager.hh"
#include <iostream>
#include <string>
#include <algorithm>

int main(int argc, char** argv) {
    std::string keyword = argc > 1 ? argv[1] : "";
    auto nist = G4NistManager::Instance();
    auto& names = nist->GetNistMaterialNames();
    std::string kw = keyword;
    std::transform(kw.begin(), kw.end(), kw.begin(), ::toupper);
    for (auto& n : names) {
        std::string upper = n;
        std::transform(upper.begin(), upper.end(), upper.begin(), ::toupper);
        if (kw.empty() || upper.find(kw) != std::string::npos) {
            std::cout << n << std::endl;
        }
    }
    return 0;
}
