# 1. Garfield++の環境変数をセット
source /home/haruki/garfieldpp/install/share/Garfield/setupGarfield.sh
export LD_LIBRARY_PATH=/home/haruki/garfieldpp/install/lib64:/home/haruki/root-6.36.00-rc1/build/lib:$LD_LIBRARY_PATH

# 2. cmake configure (すでに一度やったのでbuild/は存在済み)
cd /home/haruki/Geant4Tutorial/D_ETCC/tools/gascalc/build
cmake .. -DCMAKE_PREFIX_PATH=/home/haruki/garfieldpp/install

# 3. ビルド
make

# 4. 実行(LD_LIBRARY_PATHが通っている状態で)
./gascalc
