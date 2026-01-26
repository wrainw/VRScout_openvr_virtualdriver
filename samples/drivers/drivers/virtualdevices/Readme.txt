# build instructions

# create build directory
mkdir build
cd build
cmake .. -G "Visual Studio 17 2022" -T v142

# build
cmake --build . --config Release