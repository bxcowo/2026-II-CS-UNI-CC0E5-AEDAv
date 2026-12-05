#include <iostream>
#include "Demos.h"
#include "containers/vector.h"

using namespace std;

// Compilar asi: make            (sin VTK)
//              make cmake      (con VTK, en build/)
// Ejecutar asi: ./main  o  ./build/main
int main() {
    DemoVector();
    DemoRaceCondition();
    DemoLinkedList();
    DemoHeap();
    DemoBinaryTree();
    DemoAVLTree();
    DemoMap();
    DemoMerkleTree();
    DemoBTree();
    DemoBPlusTree();
    DemoRTree();
    DemoTreeConcurrency();
    DemoTreeVTK();
    DemoGraph();
    DemoGraphSearch();
    DemoGraphConcurrency();
    DemoGraphVTK();
    return 0;
}