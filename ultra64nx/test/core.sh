# 시험 프로그램 만들기: core.sh 출력
cd "$(dirname "$0")" && ${CXX:-g++} -std=c++20 -O2 -Wall -Wextra -Wno-misleading-indentation core_test.cpp ../src/bytes.cpp ../src/nsp.cpp ../src/patch.cpp ../src/nso.cpp -o "${1:-/tmp/core_test}"
