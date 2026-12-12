#include <iostream>
#include <fstream> // ofstream para escribir en archivo
#include <string>
#include <string_view>
#include <thread>
#include <vector>
#include <map>
#include <sstream>
#include <algorithm>
#include <atomic>
#include <random>
#include <set>
#include <cmath>
#include <tuple>
#include <stdexcept>
#include "foreach.h"
#include "containers/vector.h"
#include "containers/linkedlist.h"
#include "containers/doublelinkedlist.h"
#include "containers/circularlinkedlist.h"
#include "containers/circulardoublelinkedlist.h"
#include "containers/Heap.h"
#include "containers/binarytree.h"
#include "containers/bplustree.h"
#include "containers/rtree.h"
#include "utilities/vtkviewer.h"
#include "containers/graph.h"
#include "containers/graphsearch.h"
#include "utilities/graphviewer.h"
#include "utilities/printcolored.h"
#include "Demos.h"
using namespace std;

void AddOne(GeneralNode<TX> &node) {
    node.value() += 1;
}

template <typename T>
void AddX(GeneralNode<T> &node, T x) {
    node.value() += x;
}

void Square(GeneralNode<TX> &node) {
    node.value() *= node.value();
}

template <typename T>
void ModX(GeneralNode<T> &node, T x) {
    node.value() %= x;
}

// Predicado generico para FirstThat/call: true si el valor del nodo es
// mayor que 'threshold'. Generico en Node y T para servir tanto a
// Vector<VectorAscTraits<TX>> (int) como a Vector<VectorAscTraits<string>>.
template <typename Node, typename T>
bool IsGreaterThan(Node &node, T threshold) {
    return node.getValue() > threshold;
}

template <typename Node>
void PrintNode(Node &node, ostream &os) {
    os << node << " ";
}
const TX NThreads = 5;

// Inserta secuencialmente cada pareja (valor, ref) de 'values' en el
// Container, una por una. La insercion concurrente queda aislada en
// DemoRaceCondition(), que es donde se estudia esa problematica.
template <typename Container>
void InsertElements(Container &container,
                     const vector<pair<typename Container::value_type, Ref>> &values) {
    for (const auto &v : values)
        container.push_back(v.first, v.second);
}

template <typename Container>
void TestContainer(Container &container,
                    const vector<pair<typename Container::value_type, Ref>> &values,
                    const string &filename) {
    InsertElements(container, values);

    // Impresion usando operador de inserción
    cout << "Container using operator<<: ";
    cout << container;
    cout << endl;

    // Escritura hacia un archivo, en modo append para acumular cada estado
    // (el archivo se deja vacio una vez al inicio, ver DemoVector)
    ofstream of(filename, ios::app);
    of << container;
    of << endl;
    of.close();

    // Escritura en pantalla usando cout directamente (operator<<)
    cout << "Container using cout directly: ";
    cout << container << endl;
}

// Prueba los recorridos del Container hacia adelante (begin/end) y hacia
// atras (rbegin/rend) solamente, imprimiendo los elementos en cada sentido.
template <typename Container>
void TestTraversal(Container &container) {
    using Node = typename Container::Node;

    cout << "Forward traversal:  [";
    container.call(PrintNode<Node>, cout);
    cout << "]" << endl;

    cout << "Backward traversal: [";
    container.rcall(PrintNode<Node>, cout);
    cout << "]" << endl;

    // Prueba de call()/FirstThat() con valor de retorno: busca el primer
    // nodo cuyo valor sea mayor que el del primer elemento del container.
    if (!container.empty()) {
        auto threshold = (*container.begin()).getValue();
        try {
            Node &found = container.FirstThat(IsGreaterThan<Node, decltype(threshold)>, threshold);
            cout << "FirstThat (primer valor > " << threshold << "): " << found << endl;
        } catch (const runtime_error &e) {
            cout << "FirstThat: ningun valor es mayor que " << threshold << endl;
        }
    }
}

// Prueba los recorridos hacia únicamente hacia adelante, especialmente para una LinkedList
template <typename Container>
void TestForwardTraversal(Container &container){
    using Node = typename Container::Node;

    cout << "Prueba de función call con std::cout para LinkedList [";
    container.call(PrintNode<Node>, cout);
    cout << "]" << endl;

    cout << "Prueba de uso de iteradores para impresión: [";
    for (auto &&node : container)
        cout << node << " ";
    cout << "]" << endl;

    // Prueba de FirstThat(): primer nodo cuyo valor sea mayor que el primero
    if (container.begin() != container.end()) {
        auto threshold = (*container.begin()).getValue();
        Node &found = container.FirstThat(IsGreaterThan<Node, decltype(threshold)>, threshold);
        cout << "FirstThat (primer valor > " << threshold << "): " << found << endl;
    }
}

void DemoVector() {
    PrintColored(cout, "Pruebas del contenedor Vector", Color::Yellow);
    // Dejamos los archivos vacios para que TestContainer acumule (append)
    // el estado del container tras cada paso
    ofstream("vector.txt", ios::trunc).close();

    // Cada elemento es una pareja (valor, ref) que se guarda en un Node;
    // el constructor initializer_list arma el Vector inicial de una vez
    Vector<VectorAscTraits<TX>> vec({{0, 10}, {1, 11}, {2, 12}, {3, 13}, {4, 14}});
    TestContainer(vec, {{5, 15}, {6, 16}, {7, 17}, {8, 18}, {9, 19}}, "vector.txt");
    TestTraversal(vec);

    ofstream("vector_str.txt", ios::trunc).close();
    Vector<VectorAscTraits<string>> strVec;
    TestContainer(strVec, {{"Hello", 1}, {"World", 2}}, "vector_str.txt");
    TestTraversal(strVec);
}

void TestCustomVector() {
    BaseVector<VectorAscTraits<TX>, Callable, Applicable, Searchable, ReverseCallable> vec({{0, 10}, {1, 11}, {2, 12}, {3, 13}, {4, 14}});

}

void DemoCustomContainer() {
    TestCustomVector();
}

// Insertamos muchos elementos (generados en un loop, no a mano)
// concurrentemente y comparamos cuantos deberian haber entrado contra
// cuantos entraron realmente. Si push_back no estuviera sincronizado
// (sin el mutex/lock_guard actual) esto perderia inserciones o crashearia;
// con el mutex protegiendo push_back/resize, deberia dar siempre 0 perdidas.
void DemoRaceCondition() {
    const size_t N = 200000;

    vector<pair<TX, Ref>> values(N);
    for (size_t i = 0; i < N; ++i)
        values[i] = {static_cast<TX>(i), static_cast<Ref>(i)};

    Vector<VectorAscTraits<TX>> vec;

    // Insercion concurrente: NThreads workers insertando en paralelo sobre
    // el mismo Vector, cada uno con un subconjunto entrelazado (stride)
    size_t n = values.size();
    vector<thread> workers;
    for (size_t t = 0; t < NThreads; ++t) {
        workers.emplace_back([&vec, &values, n, t](){
            for (size_t i = t; i < n; i += NThreads)
                vec.push_back(values[i].first, values[i].second);
        });
    }
    for (auto &worker : workers)
        worker.join();

    TXX expectedSum = 0;
    for (auto &v : values) expectedSum += v.first;

    TXX actualSum = 0;
    for (size_t i = 0; i < vec.size(); ++i) actualSum += vec[i].getValue();

    cout << "DemoRaceCondition: se esperaban " << N << " elementos, "
         << "el Vector quedo con " << vec.size() << endl;
    cout << "  suma esperada = " << expectedSum
         << ", suma obtenida = " << actualSum << endl;

    if (vec.size() != N || actualSum != expectedSum)
        cout << "  *** Race condition detectada: se perdieron inserciones (push_back / resize sin sincronizar) ***" << endl;
    else
        cout << "  No se perdio ningun elemento: el mutex de push_back/resize "
             << "sincroniza correctamente las inserciones concurrentes" << endl;
}

template <typename Container>
void TestLinkedList(Container &list, const string &filename) {
    ofstream(filename, ios::trunc).close();

    // Pruebas de push_back
    TestContainer(list, {{5, 15}, {1, 11}, {8, 18}, {3, 13}}, filename);
    TestForwardTraversal(list);

    InsertElements(list, {{0, 10}, {1, 11}, {2, 12}, {3, 13}, {4, 14}});

    // Pruebas de insert
    list.insert(4, 12);
    list.insert(11, 20);
    list.insert(7, 6);
    cout << "Lista luego de hacer 3 inserts: " << list << endl;

    // Prueba de ApplyFunction
    list.ApplyFunction(AddOne);
    cout << "Lista tras usar AddOne a sus elementos: " << list << endl;
    list.ApplyFunction(AddX<TX>, TX(10));
    cout << "Lista tras usar AddX(10) a sus elementos: " << list << endl;

    // Prueba de clear
    list.clear();
    cout << "Lista luego de usar clear: " << list << endl;
    list.push_back(10, 2);
    cout << "Lista luego de un nuevo push_back: " << list << endl;

    // Prueba de lectura y asignacion (operator=)
    Container new_list;
    ifstream in(filename);
    in >> new_list;
    in.close();
    cout << "Lista leida desde archivo: " << new_list << endl;
    TestForwardTraversal(new_list);

    list = new_list;
}

template <typename DoubleContainer>
void TestDoubleLinkedListSpecifics(DoubleContainer &list) {
    TestTraversal(list);

    list.clear();
    list.insert(5, 50);
    list.insert(1, 10);
    list.insert(9, 90);
    list.insert(6, 60);
    cout << "Lista tras inserts en cabeza, cola y medio: " << list << endl;
    TestTraversal(list);
}

void DemoLinkedList()
{
    cout << "\n";
    PrintColored(cout, "Pruebas para LinkedList", Color::Yellow);
    LinkedList<LinkedListAscTraits<TX>> list;
    TestLinkedList(list, "linkedlist.txt");

    cout << "\n";
    PrintColored(cout, "Pruebas para DoubleLinkedList", Color::Yellow);
    DoubleLinkedList<DoubleLinkedListAscTraits<TX>> dlist;
    TestLinkedList(dlist, "doublelinkedlist.txt");
    TestDoubleLinkedListSpecifics(dlist);

    cout << "\n";
    PrintColored(cout, "Pruebas para CircularLinkedList", Color::Yellow);
    CircularLinkedList<LinkedListAscTraits<TX>> clist;
    TestLinkedList(clist, "circularlinkedlist.txt");

    cout << "\n";
    PrintColored(cout, "Pruebas para CircularDoubleLinkedList", Color::Yellow);
    CircularDoubleLinkedList<DoubleLinkedListAscTraits<TX>> cdlist;
    TestLinkedList(cdlist, "circulardoublelinkedlist.txt");
    TestDoubleLinkedListSpecifics(cdlist);
}

template <typename Heap>
void InitHeap(Heap &heap) {
    heap.push(50, 5);
    heap.push(20, 2);
    heap.push(80, 8);
    heap.push(10, 1);
    heap.push(30, 3);
    heap.push(70, 7);
    cout << "Tras inserciones: " << heap << endl;
}

template <typename Heap>
void ExtractHeap(Heap &heap) {
    cout << "Tras extracción: ";
    while (!heap.empty()) {
        auto node = heap.pop();
        cout << node.getValue() << " ";
    }
    cout << endl;
}

template <typename Heap>
void TestHeap(Heap& heap) {
    InitHeap(heap);
    ExtractHeap(heap);
    InitHeap(heap);
    heap.ApplyFunction(AddOne);
    cout << "Tras aplicar AddOne: " << heap << endl;
    TX m = 13;
    heap.ApplyFunction(ModX<TX>, TX(m));
    cout << "Tras aplicar mod " << m << ": " << heap << endl;
    ExtractHeap(heap);
    cout << endl;
}

void DemoHeap() {
    cout << "\n";
    PrintColored(cout, "Pruebas para MinHeap", Color::Yellow);
    MinHeap minHeap;
    TestHeap(minHeap);

    cout << "\n";
    PrintColored(cout, "Pruebas para MaxHeap", Color::Yellow);
    MaxHeap maxHeap;
    TestHeap(maxHeap);
}

template <typename TreeContainer>
void TestBinaryTree(TreeContainer &tree, const string &filename) {
    ofstream(filename, ios::trunc).close();

    // Pruebas de insercion y persistencia
    TestContainer(tree, {{50, 5}, {20, 2}, {80, 8}, {10, 1}, {30, 3}, {70, 7}, {90, 9}}, filename);
    // Recorrido in-order
    TestTraversal(tree);

    tree.ApplyFunction(AddOne);
    cout << "Arbol tras usar AddOne: " << tree << endl;
    tree.ApplyFunction(AddX<TX>, TX(10));
    cout << "Arbol tras usar AddX(10): " << tree << endl;

    tree.clear();
    cout << "Arbol luego de usar clear: " << tree << endl;

    // lectura
    TreeContainer new_tree;
    ifstream in(filename);
    in >> new_tree;
    in.close();
    cout << "Arbol leido desde archivo: " << new_tree << endl;

    tree = new_tree;
    cout << "Arbol tras operator=: " << tree << endl;
}

void DemoBinaryTree() {
    cout << "\n";
    PrintColored(cout, "Pruebas para BinaryTree", Color::Yellow);
    BinaryTree<BinaryTreeAscTraits<TX>> tree;
    TestBinaryTree(tree, "binarytree.txt");
}

int suma(int a, int b)           {    return a+b;    }
int resta(int a, int b)          {    return a-b;    }
int multiplicacion(int a, int b) {    return a*b;    }
int division(int a, int b)       {    return a/b;    }

void DemoPointersToFunctions(){
    cout << "\n";
    PrintColored(cout, "Pruebas para Punteros a Funciones", Color::Yellow);
    int (*pFunc1)(int,int) = &suma;
    int x = 5, y = 10;
    cout << "Suma(1) de " << x << " y " << y << " es: " << pFunc1(x,y) << endl;

    auto pFunc2 = &suma;
    cout << "Suma de " << x << " y " << y << " es: " << pFunc2(x,y) << endl;

    int ope;
    cout << "Ingrese operacion a realizar (0: suma, 1: resta, 2: multiplicacion, 3: division): ";
    cin >> ope;
    switch(ope){
        case 0: pFunc1 = &suma;           break;
        case 1: pFunc1 = &resta;          break;
        case 2: pFunc1 = &multiplicacion; break;
        case 3: pFunc1 = &division;       break;
        default: cout << "Operacion invalida" << endl; return;
    }
    cout << "Suma (switch) de " << x << " y " << y << " es: " << pFunc1(x,y) << endl;

    int (*vpf[4])(int,int) = {&suma, &resta, &multiplicacion, &division};
    cout << "Ingrese operacion a realizar (0: suma, 1: resta, 2: multiplicacion, 3: division): ";
    cin >> ope;
    int rpta = (*vpf[ope])(x,y);
    cout << "Suma (vpf): " << rpta << endl;

    using FuncPtr = int(*)(int,int);
    map<int, FuncPtr> m1 = {
        {0, &suma},
        {5, &resta},
        {8, &multiplicacion},
        {9, &division}
    };
    cout << "Ingrese operacion a realizar (0: suma, 5: resta, 8: multiplicacion, 9: division): ";
    cin >> ope;
    rpta = m1[ope](x,y);
    cout << "Suma (map): " << rpta << endl;

    enum OPE_TYPE {
        SUMA = 0,
        RESTA = 1,
        MULTIPLICACION = 2,
        DIVISION = 3
    };
    map<OPE_TYPE, FuncPtr> m2 = {
        {OPE_TYPE::SUMA, &suma},
        {OPE_TYPE::RESTA, &resta},
        {OPE_TYPE::MULTIPLICACION, &multiplicacion},
        {OPE_TYPE::DIVISION, &division}
    };
    cout << "Ingrese operacion a realizar (" << OPE_TYPE::SUMA << ": suma, " << OPE_TYPE::RESTA << ": resta, " << OPE_TYPE::MULTIPLICACION << ": multiplicacion, " << OPE_TYPE::DIVISION << ": division): ";
    cin >> ope;
    rpta = m2[static_cast<OPE_TYPE>(ope)](x,y);
    cout << "Suma (map con enum): " << rpta << endl;
}
// ============================================================== Arboles paginados (B+ tree, R-tree)

template <typename TreeContainer>
void PrintBTreeStatus(const TreeContainer &tree) {
    cout << "Orden: " << tree.order()
         << ", altura: " << tree.height()
         << ", claves: " << tree.size()
         << ", valido: " << boolalpha << tree.isValid() << endl;
}

template <typename TreeContainer>
void TestBTreeOrders(const vector<pair<TX, Ref>> &values) {
    cout << "\nMismos datos con distinto orden:" << endl;
    for (size_t order : {3, 4, 5}) {
        TreeContainer tree(order);
        InsertElements(tree, values);
        tree.PrintVertical();
        PrintBTreeStatus(tree);
    }

    // Un orden menor a 3 no tiene sentido: se ajusta al minimo
    TreeContainer tiny(1);
    cout << "Orden pedido 1, orden usado: " << tiny.order() << endl;
}

template <typename TreeContainer>
void TestBTreeDuplicates() {
    // Valores repetidos con distinto Ref: se recorren en orden de llegada
    TreeContainer tree({{5, 1}, {3, 2}, {5, 3}, {7, 4}, {5, 5}, {3, 6}}, 3);
    cout << "\nDuplicados en orden: [";
    tree.call(PrintNode<typename TreeContainer::Node>, cout);
    cout << "]" << endl;
    tree.PrintVertical();

    // Con Ref se elimina exactamente ese par
    tree.remove(5, 3);
    cout << "Tras eliminar (5,3): [";
    tree.call(PrintNode<typename TreeContainer::Node>, cout);
    cout << "]" << endl;

    // Sin Ref se elimina la primera ocurrencia
    tree.remove(3);
    cout << "Tras eliminar 3: [";
    tree.call(PrintNode<typename TreeContainer::Node>, cout);
    cout << "]" << endl;
    PrintBTreeStatus(tree);

    try {
        tree.remove(5, 99);
    } catch (const out_of_range &e) {
        cout << "Error esperado: " << e.what() << endl;
    }
}


template <typename TreeContainer>
void TestBinaryRoundTrip(const TreeContainer &tree, const string &filename) {
    {
        ofstream out(filename, ios::binary | ios::trunc);
        tree.saveBinary(out);
    }

    TreeContainer loaded;
    ifstream in(filename, ios::binary);
    loaded.loadBinary(in);
    in.close();

    bool same = loaded.size() == tree.size() && loaded.height() == tree.height()
             && loaded.order() == tree.order();
    auto it = tree.begin();
    for (const auto &node : loaded) {
        if (it == tree.end() || !((*it).getValue() == node.getValue()) || (*it).getRef() != node.getRef()) {
            same = false;
            break;
        }
        ++it;
    }

    cout << "Persistencia binaria (" << filename << "): " << loaded.size()
         << " elementos, altura " << loaded.height()
         << ", misma forma y contenido: " << boolalpha << (same && it == tree.end())
         << ", valido: " << loaded.isValid() << endl;

    // Un archivo de texto no es un arbol binario valido
    istringstream wrong("[(1,1),(2,2)]");
    try {
        loaded.loadBinary(wrong);
    } catch (const runtime_error &e) {
        cout << "Error esperado: " << e.what() << endl;
    }
}

// Semilla de los generadores aleatorios (std::mt19937)
using Seed = mt19937::result_type;

template <typename TreeContainer>
void TestBPlusStress(size_t order, size_t operations, Seed seed) {
    using Compare = typename TreeContainer::Compare;
    auto byValue = [](const pair<TX, Ref> &a, const pair<TX, Ref> &b) { return Compare()(a.first, b.first); };
    multiset<pair<TX, Ref>, decltype(byValue)> reference(byValue);

    TreeContainer tree(order);
    mt19937 rng(seed);
    vector<pair<TX, Ref>> live;
    Ref nextRef = 0;
    bool valid = true;

    for (size_t op = 0; op < operations && valid; ++op) {
        if (live.empty() || rng() % 3) {
            const TX value = TX(rng() % 100);
            tree.insert(value, ++nextRef);
            reference.insert({value, nextRef});
            live.push_back({value, nextRef});
        } else {
            const size_t pick = rng() % live.size();
            const auto victim = live[pick];
            live.erase(live.begin() + ptrdiff_t(pick));
            tree.remove(victim.first, victim.second);
            auto it = reference.lower_bound({victim.first, 0});
            while (it->second != victim.second) ++it;
            reference.erase(it);
        }
        valid = tree.isValid() && tree.size() == reference.size();
    }

    auto expected = reference.begin();
    for (const auto &node : tree) {
        if (expected == reference.end() || node.getValue() != expected->first || node.getRef() != expected->second) {
            valid = false;
            break;
        }
        ++expected;
    }

    cout << "Estres orden " << order << ": " << operations << " operaciones, "
         << tree.size() << " claves, altura " << tree.height()
         << ", igual a std::multiset y valido: " << boolalpha << valid << endl;
}

template <typename TreeContainer>
void TestBPlusTree(TreeContainer &tree, const string &filename, TX lo, TX hi) {
    ofstream(filename, ios::trunc).close();

    const vector<pair<TX, Ref>> values = {
        {8, 18}, {3, 13}, {10, 20}, {1, 11}, {6, 16},
        {14, 24}, {4, 14}, {7, 17}, {13, 23}
    };

    // Insercion y persistencia en texto (solo se guardan las hojas)
    TestContainer(tree, values, filename);

    cout << "Arbol B+ tras insertar (las paginas internas solo tienen separadores):" << endl;
    tree.PrintVertical();
    tree.PrintLeaves();
    PrintBTreeStatus(tree);
    cout << "Hojas: " << tree.leafCount() << endl;

    // Recorridos por la lista de hojas en ambos sentidos y FirstThat
    TestTraversal(tree);

    // Busqueda puntual
    for (TX value : {6, 9}) {
        auto found = tree.find(value);
        cout << "find(" << value << "): ";
        if (found) cout << *found << endl;
        else cout << "no existe" << endl;
    }

    // Consulta por rango sobre la lista de hojas
    cout << "range(" << lo << ", " << hi << "): [";
    size_t visited = tree.range(lo, hi, [](const auto &node) { cout << node << " "; });
    cout << "] -> " << visited << " elementos" << endl;

    cout << "Desde lower_bound(" << lo << "): [";
    for (auto it = tree.lower_bound(lo); it != tree.end(); ++it)
        cout << *it << " ";
    cout << "]" << endl;

    // Lectura con otro orden: el archivo de texto no depende de la forma
    TreeContainer new_tree(4);
    ifstream in(filename);
    in >> new_tree;
    in.close();
    cout << "Arbol B+ leido desde archivo (orden 4): " << new_tree << endl;
    new_tree.PrintVertical();
    PrintBTreeStatus(new_tree);

    TestBTreeOrders<TreeContainer>(values);
    TestBTreeDuplicates<TreeContainer>();

    // Eliminaciones con prestamos y fusiones de hojas y de paginas internas
    TreeContainer removal(3);
    for (TX value = 1; value <= 12; ++value)
        removal.insert(value, Ref(value));
    cout << "\nArbol B+ de orden 3 con 1..12:" << endl;
    removal.PrintVertical();
    removal.PrintLeaves();

    for (TX value : {12, 1, 2, 7, 8}) {
        removal.remove(value);
        cout << "Tras eliminar " << value << ":" << endl;
        removal.PrintVertical();
        removal.PrintLeaves();
        PrintBTreeStatus(removal);
    }

    try {
        removal.remove(999);
    } catch (const out_of_range &e) {
        cout << "Error esperado: " << e.what() << endl;
    }

    // Copia, movimiento y persistencia binaria
    TreeContainer copied(removal);
    copied.insert(20, 20);
    cout << "\nCopia con 20 agregado: " << copied << endl;
    cout << "Original sin cambios:  " << removal << endl;
    TreeContainer moved(std::move(copied));
    cout << "Tras mover la copia: " << moved << ", copia vacia: " << boolalpha << copied.empty() << endl;

    TreeContainer large(5);
    for (TX value = 1; value <= 1000; ++value)
        large.insert(value, Ref(value));
    cout << "\n1000 claves insertadas" << endl;
    PrintBTreeStatus(large);
    TestBinaryRoundTrip(large, filename.substr(0, filename.find('.')) + ".bin");

    for (TX value = 2; value <= 1000; value += 2)
        large.remove(value);
    cout << "Tras eliminar los pares" << endl;
    PrintBTreeStatus(large);

    for (size_t order : {3, 4, 7})
        TestBPlusStress<TreeContainer>(order, 2000, Seed(order * 17));

    TreeContainer empty_tree;
    cout << "Arbol B+ vacio: " << empty_tree
         << ", begin() == end(): " << (empty_tree.begin() == empty_tree.end()) << endl;
}

void DemoBPlusTree() {
    cout << "\n";
    PrintColored(cout, "Pruebas para BPlusTree ascendente", Color::Yellow);
    BPlusTree<BPlusTreeAscTraits<TX>> asc_tree;
    TestBPlusTree(asc_tree, "bplustree_asc.txt", 4, 10);

    cout << "\n";
    PrintColored(cout, "Pruebas para BPlusTree descendente", Color::Yellow);
    BPlusTree<BPlusTreeDescTraits<TX>> desc_tree;
    TestBPlusTree(desc_tree, "bplustree_desc.txt", 10, 4);
}

using Rect2 = Rect<Real, 2>;
using Rect3 = Rect<Real, 3>;

// Rectangulos aleatorios (semilla fija) dentro de [0, 100]^Dim
template <size_t Dim>
vector<pair<Rect<Real, Dim>, Ref>> RandomRects(size_t count, Seed seed, Real maxSide) {
    mt19937 rng(seed);
    uniform_real_distribution<Real> position(0.0, 100.0), side(0.5, maxSide);
    vector<pair<Rect<Real, Dim>, Ref>> rects;
    for (size_t i = 0; i < count; ++i) {
        typename Rect<Real, Dim>::Point lo, hi;
        for (size_t d = 0; d < Dim; ++d) {
            lo[d] = round(position(rng));
            hi[d] = lo[d] + round(side(rng));
        }
        rects.push_back({Rect<Real, Dim>::box(lo, hi), Ref(i + 1)});
    }
    return rects;
}

template <typename TreeContainer>
void PrintRTreeStatus(const TreeContainer &tree) {
    cout << "M: " << tree.order() << ", m: " << tree.minFill()
         << ", altura: " << tree.height() << ", entradas: " << tree.size()
         << ", splits: " << tree.splitCount()
         << ", valido: " << boolalpha << tree.isValid() << endl;
}

// Refs de las entradas que devuelve una consulta, ordenadas
template <typename Nodes>
vector<Ref> SortedRefs(const Nodes &nodes) {
    vector<Ref> refs;
    for (const auto &node : nodes) refs.push_back(node.getRef());
    sort(refs.begin(), refs.end());
    return refs;
}

template <typename TreeContainer>
void TestRTreeQuality(string_view name, const vector<pair<typename TreeContainer::Box, Ref>> &rects) {
    TreeContainer tree(8);
    for (const auto &[box, ref] : rects) tree.insert(box, ref);

    // Consultas aleatorias comparadas contra una busqueda lineal
    mt19937 rng(7);
    uniform_real_distribution<Real> position(0.0, 90.0);
    size_t mismatches = 0, found = 0;
    for (size_t q = 0; q < 100; ++q) {
        typename TreeContainer::Point lo, hi;
        for (size_t d = 0; d < TreeContainer::Box::dimension; ++d) {
            lo[d] = position(rng);
            hi[d] = lo[d] + 10.0;
        }
        const auto window = TreeContainer::Box::box(lo, hi);
        vector<Ref> expected;
        for (const auto &[box, ref] : rects)
            if (box.overlaps(window)) expected.push_back(ref);
        sort(expected.begin(), expected.end());
        const auto got = SortedRefs(tree.query(window));
        found += got.size();
        mismatches += got != expected;
    }

    cout << "Split " << name << ": altura " << tree.height()
         << ", splits " << tree.splitCount()
         << ", area total de MBR internos " << tree.coverage()
         << ", 100 consultas (" << found << " resultados) iguales a busqueda lineal: "
         << boolalpha << (mismatches == 0) << ", valido: " << tree.isValid() << endl;
}

void DemoRTree() {
    cout << "\n";
    PrintColored(cout, "Pruebas para RTree 2D (split cuadratico de Guttman)", Color::Yellow);

    QuadraticRTree<Real, 2> tree(4);
    tree.setSplitObserver([](const Rect2 &a, const Rect2 &b, size_t level) {
        cout << "  split en nivel " << level << ": " << a << " | " << b << endl;
    });

    const vector<pair<Rect2, Ref>> rects = {
        {Rect2::box({1, 1}, {3, 4}), 1},     {Rect2::box({2, 6}, {5, 8}), 2},
        {Rect2::box({8, 1}, {10, 3}), 3},    {Rect2::box({12, 12}, {14, 15}), 4},
        {Rect2::box({6, 5}, {7, 7}), 5},     {Rect2::box({15, 2}, {18, 4}), 6},
        {Rect2::box({11, 6}, {13, 9}), 7},   {Rect2::box({16, 10}, {19, 13}), 8},
        {Rect2::box({3, 12}, {6, 14}), 9},   {Rect2::point({9, 9}), 10},
        {Rect2::box({1, 16}, {4, 19}), 11},  {Rect2::box({7, 15}, {9, 18}), 12},
    };

    ofstream("rtree.txt", ios::trunc).close();
    cout << "Insercion (ChooseLeaf -> split -> AdjustTree):" << endl;
    TestContainer(tree, rects, "rtree.txt");
    tree.PrintVertical();
    PrintRTreeStatus(tree);
    if (auto box = tree.bounds()) cout << "MBR de la raiz: " << *box << endl;

    cout << "Recorrido por las hojas: [";
    tree.call(PrintNode<QuadraticRTree<Real, 2>::Node>, cout);
    cout << "]" << endl;

    // Consultas espaciales
    const Rect2 window = Rect2::box({0, 0}, {8, 8});
    cout << "search" << window << " (solapamiento): [";
    tree.search(window, [](const auto &node) { cout << node << " "; });
    cout << "]" << endl;

    cout << "contained" << window << ": [";
    tree.contained(window, [](const auto &node) { cout << node << " "; });
    cout << "]" << endl;

    cout << "searchPoint(9 9): [";
    tree.searchPoint({9, 9}, [](const auto &node) { cout << node << " "; });
    cout << "]" << endl;

    // Persistencia en texto: se reinserta, la forma puede cambiar
    QuadraticRTree<Real, 2> from_text(4);
    ifstream in("rtree.txt");
    in >> from_text;
    in.close();
    cout << "RTree leido desde archivo: " << from_text.size() << " entradas, valido: "
         << boolalpha << from_text.isValid() << endl;

    // Borrado con CondenseTree: las paginas con menos de m entradas se
    // eliminan y sus entradas se reinsertan en su nivel
    tree.setSplitObserver(nullptr);
    for (Ref ref : {1, 2, 5, 10}) {
        const auto &entry = rects[size_t(ref - 1)];
        tree.remove(entry.first, entry.second);
        cout << "Tras eliminar #" << ref << " " << entry.first << ":" << endl;
        tree.PrintVertical();
        PrintRTreeStatus(tree);
    }

    try {
        tree.remove(Rect2::point({50, 50}));
    } catch (const out_of_range &e) {
        cout << "Error esperado: " << e.what() << endl;
    }

    TestBinaryRoundTrip(tree, "rtree.bin");

    // Copia y movimiento
    QuadraticRTree<Real, 2> copied(tree);
    copied.insert(Rect2::box({20, 20}, {22, 22}), 99);
    cout << "Copia con #99: " << copied.size() << " entradas; original: " << tree.size() << endl;
    QuadraticRTree<Real, 2> moved(std::move(copied));
    cout << "Tras mover la copia: " << moved.size() << " entradas, copia vacia: " << copied.empty() << endl;

    cout << "\n";
    PrintColored(cout, "RTree: split cuadratico vs lineal (2000 rectangulos)", Color::Yellow);
    const auto many = RandomRects<2>(2000, 42, 6.0);
    TestRTreeQuality<QuadraticRTree<Real, 2>>(QuadraticSplit::name, many);
    TestRTreeQuality<LinearRTree<Real, 2>>(LinearSplit::name, many);

    cout << "\n";
    PrintColored(cout, "RTree: estres con borrados (CondenseTree)", Color::Yellow);
    for (size_t order : {3, 5, 8}) {
        QuadraticRTree<Real, 2> stress(order);
        mt19937 rng{Seed(order)};
        vector<pair<Rect2, Ref>> live;
        bool valid = true;
        size_t step = 0;
        for (const auto &entry : RandomRects<2>(1500, Seed(order) + 100, 8.0)) {
            stress.insert(entry.first, entry.second);
            live.push_back(entry);
            if (++step % 3 == 0) {
                const size_t pick = rng() % live.size();
                stress.remove(live[pick].first, live[pick].second);
                live.erase(live.begin() + ptrdiff_t(pick));
            }
            valid = valid && stress.isValid() && stress.size() == live.size();
        }
        cout << "M = " << order << ": " << step << " inserciones, " << step / 3
             << " borrados, altura " << stress.height() << ", valido en cada paso: " << boolalpha << valid << endl;
    }

    cout << "\n";
    PrintColored(cout, "RTree 3D", Color::Yellow);
    QuadraticRTree<Real, 3> cube(5);
    for (const auto &[box, ref] : RandomRects<3>(60, 3, 12.0))
        cube.insert(box, ref);
    PrintRTreeStatus(cube);
    const Rect3 room = Rect3::box({0, 0, 0}, {40, 40, 40});
    cout << "Entradas que tocan " << room << ": " << cube.query(room).size() << endl;
    TestBinaryRoundTrip(cube, "rtree3d.bin");
}

// Varios hilos escriben y leen el mismo arbol a la vez. Los lectores usan el
// lock compartido (pueden trabajar en paralelo) y los escritores el exclusivo.
template <typename TreeContainer, typename Insert, typename Remove, typename Read>
void TestTreeConcurrency(const string &name, TreeContainer &tree, Insert insert, Remove remove, Read read) {
    const size_t PerThread = 400;
    atomic<bool>   writing{true};
    atomic<size_t> reads{0};

    vector<thread> readers;
    for (TX r = 0; r < NThreads; ++r) {
        readers.emplace_back([&, r] {
            size_t i = size_t(r);
            while (writing.load()) {
                read(tree, i++);
                reads.fetch_add(1);
            }
        });
    }

    vector<thread> writers;
    for (TX w = 0; w < NThreads; ++w) {
        writers.emplace_back([&, w] {
            for (size_t i = 0; i < PerThread; ++i)
                insert(tree, size_t(w) * PerThread + i);
            // Cada escritor borra la mitad de lo que inserto
            for (size_t i = 0; i < PerThread; i += 2)
                remove(tree, size_t(w) * PerThread + i);
        });
    }

    for (auto &writer : writers) writer.join();
    writing.store(false);
    for (auto &reader : readers) reader.join();

    const size_t expected = size_t(NThreads) * PerThread / 2;
    cout << name << ": " << NThreads << " escritores y " << NThreads << " lectores, "
         << reads.load() << " lecturas; elementos " << tree.size() << " (esperado " << expected
         << "), valido: " << boolalpha << tree.isValid() << endl;
}

void DemoTreeConcurrency() {
    cout << "\n";
    PrintColored(cout, "Concurrencia lectores/escritor en arboles paginados", Color::Yellow);

    BPlusTree<BPlusTreeAscTraits<TX>> bplus(5);
    TestTreeConcurrency("BPlusTree", bplus,
        [](auto &t, size_t i) { t.insert(TX(i), Ref(i)); },
        [](auto &t, size_t i) { t.remove(TX(i), Ref(i)); },
        [](const auto &t, size_t i) { t.range(TX(i % 2000), TX(i % 2000 + 50), [](const auto &) {}); });

    auto cell = [](size_t i) {
        const Real x = Real(i % 50) * 2.0, y = Real(i / 50) * 2.0;
        return Rect2::box({x, y}, {x + 1.5, y + 1.5});
    };
    QuadraticRTree<Real, 2> rtree(6);
    TestTreeConcurrency("RTree", rtree,
        [&](auto &t, size_t i) { t.insert(cell(i), Ref(i)); },
        [&](auto &t, size_t i) { t.remove(cell(i), Ref(i)); },
        [&](const auto &t, size_t i) { t.search(Rect2::box({Real(i % 90), 0}, {Real(i % 90) + 10, 80}), [](const auto &) {}); });
}

void DemoTreeVTK() {
    cout << "\n";
    PrintColored(cout, "Visualizacion con VTK", Color::Yellow);
#ifdef AED_WITH_VTK
    const bool interactive = VtkInteractiveRequested();

    BPlusTree<BPlusTreeAscTraits<TX>> bplus(4);
    for (TX value = 1; value <= 20; ++value)
        bplus.insert(value, Ref(value));
    ShowTreeGraph(bplus, {"BPlusTree de orden 4 con 1..20 (rojo: lista de hojas)", "bplustree.png", interactive});

    QuadraticRTree<Real, 2> rtree(5);
    for (const auto &[box, ref] : RandomRects<2>(80, 11, 9.0))
        rtree.insert(box, ref);
    ShowRTreeBoxes(rtree, {"RTree 2D (M = 5, split cuadratico): objetos y MBR por nivel", "rtree.png", interactive});
    // Grafo de paginas de un R-tree mas pequeno: las internas muestran su nivel y su MBR
    QuadraticRTree<Real, 2> small(4);
    for (const auto &[box, ref] : RandomRects<2>(30, 11, 9.0))
        small.insert(box, ref);
    using RPage = QuadraticRTree<Real, 2>::Page;
    ShowTreeGraph(small, {"RTree 2D (M = 4): paginas; hojas con las Ref de los objetos", "rtree_graph.png", interactive},
                  [&](const RPage &page) {
                      if (page.m_isLeaf) return small.pageLabel(page);
                      ostringstream text;
                      text << "N" << page.m_level << " " << page.mbr();
                      return text.str();
                  });

    QuadraticRTree<Real, 3> cube(5);
    for (const auto &[box, ref] : RandomRects<3>(40, 5, 12.0))
        cube.insert(box, ref);
    ShowRTreeBoxes(cube, {"RTree 3D (M = 5)", "rtree3d.png", interactive});

    cout << "Imagenes generadas: bplustree.png, rtree.png, rtree_graph.png, rtree3d.png" << endl;
    if (!interactive)
        cout << "Para abrir las ventanas interactivas: AED_VTK_INTERACTIVE=1 ./build/main" << endl;
#else
    cout << "VTK no disponible en este build. Compile con CMake (make cmake) para generar las imagenes." << endl;
#endif
}

// ============================================================== Grafos

using CityGraph = UndirectedGraph<string>;
using GridGraph = UndirectedGraph<TX>;

// Distritos de Lima con posiciones ilustrativas (km, no son coordenadas reales).
// El peso de cada arista es la distancia en linea recta por 1.25, asi la
// heuristica euclidiana de A* es admisible.
CityGraph BuildCityGraph() {
    CityGraph city;
    const vector<tuple<Ref, string, Real, Real>> districts = {
        {1, "Callao", 0, 10},          {2, "San Miguel", 4, 8},      {3, "Pueblo Libre", 6, 8.5},
        {4, "Jesus Maria", 7.5, 9.5},  {5, "Cercado", 8.5, 12},      {6, "Lince", 9, 8.5},
        {7, "San Isidro", 10, 7},      {8, "Miraflores", 10.5, 4.5}, {9, "Barranco", 10.5, 2},
        {10, "Surquillo", 12, 5.5},    {11, "San Borja", 13.5, 7.5}, {12, "La Victoria", 11.5, 10},
        {13, "Surco", 15, 4},          {14, "La Molina", 19, 6},     {15, "Ate", 19, 10},
    };
    for (const auto &[ref, name, x, y] : districts)
        city.addVertex(name, ref, CityGraph::Point{x, y});

    const vector<pair<Ref, Ref>> roads = {
        {1, 2}, {1, 5}, {2, 3}, {2, 8}, {3, 4}, {3, 6}, {4, 5}, {4, 6}, {5, 12}, {6, 7},
        {6, 12}, {7, 8}, {7, 10}, {7, 11}, {8, 9}, {8, 10}, {9, 13}, {10, 11}, {10, 13},
        {11, 12}, {11, 13}, {11, 15}, {12, 15}, {13, 14}, {14, 15},
    };
    for (const auto &[u, v] : roads) {
        const auto a = *city.position(u), b = *city.position(v);
        city.addEdge(u, v, round(hypot(a[0] - b[0], a[1] - b[1]) * 1.25 * 10) / 10);
    }
    return city;
}

// Grilla de Width x Height celdas con dos paredes (celdas que no existen)
// con un hueco cada una. El Ref de la celda (x, y) es y * Width + x.
constexpr TX GridWidth = 22, GridHeight = 14;

GridGraph BuildGridGraph() {
    GridGraph grid;
    auto wall = [](TX x, TX y) {
        return (x == 7 && y != 2) || (x == 14 && y != GridHeight - 3) || (y == 6 && x > 14 && x < 20);
    };
    for (TX y = 0; y < GridHeight; ++y)
        for (TX x = 0; x < GridWidth; ++x)
            if (!wall(x, y)) grid.addVertex(TX(y * GridWidth + x), Ref(y * GridWidth + x), GridGraph::Point{Real(x), Real(y)});
    for (TX y = 0; y < GridHeight; ++y) {
        for (TX x = 0; x < GridWidth; ++x) {
            const Ref here = y * GridWidth + x;
            if (!grid.contains(here)) continue;
            if (x + 1 < GridWidth && grid.contains(here + 1)) grid.addEdge(here, here + 1, 1.0);
            if (y + 1 < GridHeight && grid.contains(here + GridWidth)) grid.addEdge(here, here + GridWidth, 1.0);
        }
    }
    return grid;
}

// Plan de estudios: arista u -> v si u es prerrequisito de v
DirectedGraph<string> BuildCourseGraph() {
    DirectedGraph<string> courses;
    const vector<pair<Ref, string>> names = {
        {1, "Programacion I"}, {2, "Matematica Discreta"}, {3, "Programacion II"},
        {4, "Estructuras de Datos"}, {5, "Algoritmos"}, {6, "Bases de Datos"},
        {7, "Compiladores"}, {8, "Inteligencia Artificial"},
    };
    for (const auto &[ref, name] : names) courses.addVertex(name, ref);
    for (const auto &[u, v] : vector<pair<Ref, Ref>>{{1, 3}, {2, 4}, {3, 4}, {4, 5}, {3, 6}, {5, 7}, {4, 7}, {5, 8}, {2, 8}})
        courses.addEdge(u, v);
    return courses;
}

template <typename Graph>
string VertexName(const Graph &graph, Ref ref) {
    ostringstream text;
    text << graph.vertex(ref)->getValue();
    return text.str();
}

template <typename Graph>
string PathText(const Graph &graph, const vector<Ref> &path) {
    string text, sep;
    for (Ref ref : path) {
        text += sep + VertexName(graph, ref);
        sep = " -> ";
    }
    return text.empty() ? "(sin camino)" : text;
}

template <typename Graph>
void PrintGraphStatus(const Graph &graph) {
    cout << (Graph::isDirected() ? "Dirigido" : "No dirigido") << ": " << graph.vertexCount()
         << " vertices, " << graph.edgeCount() << " aristas, valido: " << boolalpha << graph.isValid() << endl;
}

void DemoGraph() {
    cout << "\n";
    PrintColored(cout, "Pruebas para Graph no dirigido (distritos de Lima, posiciones ilustrativas)", Color::Yellow);
    CityGraph city = BuildCityGraph();
    PrintGraphStatus(city);

    cout << "Vecinos de San Isidro: ";
    for (const auto &edge : city.neighbors(7))
        cout << VertexName(city, edge.to) << " (" << edge.weight << " km) ";
    cout << endl;
    cout << "Peso Miraflores - Barranco: " << *city.weight(8, 9) << ", y en sentido inverso: " << *city.weight(9, 8) << endl;
    cout << "Recorrido de vertices (mixin call): [";
    city.call(PrintNode<CityGraph::Node>, cout);
    cout << "]" << endl;

    // Persistencia en texto (nombres con espacios entre comillas)
    {
        ofstream out("graph_lima.txt", ios::trunc);
        out << city;
    }
    CityGraph from_text;
    ifstream in("graph_lima.txt");
    in >> from_text;
    in.close();
    cout << "Leido desde graph_lima.txt: ";
    PrintGraphStatus(from_text);

    // Persistencia binaria: tambien conserva el orden de las listas de adyacencia
    {
        ofstream out("graph_lima.bin", ios::binary | ios::trunc);
        city.saveBinary(out);
    }
    CityGraph from_binary;
    ifstream bin("graph_lima.bin", ios::binary);
    from_binary.loadBinary(bin);
    bool same = true;
    city.forEachVertex([&](const auto &node, const auto &) {
        same = same && from_binary.neighbors(node.getRef()) == city.neighbors(node.getRef());
    });
    cout << "Leido desde graph_lima.bin, mismas adyacencias: " << boolalpha << same << endl;

    istringstream wrong("[(1,1)]");
    try {
        from_binary.loadBinary(wrong);
    } catch (const runtime_error &e) {
        cout << "Error esperado: " << e.what() << endl;
    }

    // Copia, modificaciones y movimiento
    CityGraph copied(city);
    copied.removeVertex(7);
    copied.removeEdge(1, 2);
    cout << "Copia sin San Isidro ni Callao - San Miguel: ";
    PrintGraphStatus(copied);
    cout << "Original sin cambios: ";
    PrintGraphStatus(city);
    CityGraph moved(std::move(copied));
    cout << "Tras mover la copia: " << moved.vertexCount() << " vertices, copia vacia: " << copied.empty() << endl;

    try {
        city.addVertex("Callao", 1);
    } catch (const invalid_argument &e) {
        cout << "Error esperado: " << e.what() << endl;
    }
    try {
        city.addEdge(1, 99);
    } catch (const out_of_range &e) {
        cout << "Error esperado: " << e.what() << endl;
    }

    cout << "\n";
    PrintColored(cout, "Pruebas para Graph dirigido (prerrequisitos)", Color::Yellow);
    auto courses = BuildCourseGraph();
    cout << courses;
    PrintGraphStatus(courses);
    cout << "Programacion II -> Estructuras: " << courses.hasEdge(3, 4)
         << ", Estructuras -> Programacion II: " << courses.hasEdge(4, 3) << endl;
    courses.removeVertex(4);
    cout << "Tras eliminar Estructuras de Datos (y sus aristas entrantes y salientes): ";
    PrintGraphStatus(courses);
}

template <typename Graph>
void PrintSearch(const Graph &graph, const string &name, const SearchResult &result) {
    cout << name << ": expandidos " << result.expanded << ", orden [";
    for (size_t i = 0; i < result.order.size(); ++i)
        cout << (i ? ", " : "") << VertexName(graph, result.order[i]);
    cout << "]" << endl;
    if (!result.path.empty())
        cout << "  camino: " << PathText(graph, result.path) << " (costo " << result.cost << ")" << endl;
}

void DemoGraphSearch() {
    cout << "\n";
    PrintColored(cout, "Busquedas en Graph: BFS, DFS y A*", Color::Yellow);
    CityGraph city = BuildCityGraph();

    PrintSearch(city, "BFS desde Callao", BreadthFirstSearch(city, 1));
    PrintSearch(city, "BFS Callao -> La Molina (menos aristas)", BreadthFirstSearch(city, 1, Ref(14)));
    PrintSearch(city, "DFS desde Callao", DepthFirstSearch(city, 1));
    PrintSearch(city, "DFS Callao -> La Molina (camino del arbol DFS)", DepthFirstSearch(city, 1, Ref(14)));

    EventRecorder recorder;
    auto astar    = AStarSearch(city, 1, 14, EuclideanHeuristic{}, recorder);
    auto dijkstra = AStarSearch(city, 1, 14, ZeroHeuristic{});
    PrintSearch(city, "A* Callao -> La Molina (euclidiana)", astar);
    PrintSearch(city, "Dijkstra (A* con h = 0)", dijkstra);
    cout << "Mismo costo: " << boolalpha << (astar.cost == dijkstra.cost)
         << ", A* expande " << astar.expanded << " vs " << dijkstra.expanded << endl;

    cout << "Primeros eventos de A*:" << endl;
    for (size_t i = 0; i < min<size_t>(8, recorder.events().size()); ++i) {
        const auto &event = recorder.events()[i];
        cout << "  " << ToString(event.kind) << " " << VertexName(city, event.vertex);
        if (event.from) cout << " desde " << VertexName(city, *event.from);
        cout << " (costo " << event.cost << ")" << endl;
    }
    cout << "Total de eventos: " << recorder.events().size() << endl;

    // Grilla con paredes: A* expande mucho menos que Dijkstra y que BFS
    GridGraph grid = BuildGridGraph();
    const Ref start = 1 * GridWidth + 1, goal = (GridHeight - 2) * GridWidth + (GridWidth - 2);
    auto gridBfs      = BreadthFirstSearch(grid, start, goal);
    auto gridDijkstra = AStarSearch(grid, start, goal, ZeroHeuristic{});
    auto gridAStar    = AStarSearch(grid, start, goal);
    cout << "\nGrilla " << GridWidth << "x" << GridHeight << " con paredes: ";
    PrintGraphStatus(grid);
    cout << "BFS: " << gridBfs.path.size() - 1 << " pasos, " << gridBfs.expanded << " expandidos" << endl;
    cout << "Dijkstra: costo " << gridDijkstra.cost << ", " << gridDijkstra.expanded << " expandidos" << endl;
    cout << "A*: costo " << gridAStar.cost << ", " << gridAStar.expanded << " expandidos" << endl;

    // Grafo dirigido: la busqueda respeta el sentido de las aristas
    auto courses = BuildCourseGraph();
    PrintSearch(courses, "BFS desde Programacion I (dirigido)", BreadthFirstSearch(courses, 1));
    auto back = BreadthFirstSearch(courses, 8, Ref(1));
    cout << "Inteligencia Artificial -> Programacion I alcanzable: " << boolalpha << back.found << endl;

    // Meta inalcanzable y pesos negativos
    city.addVertex("Isla San Lorenzo", 99, CityGraph::Point{-3, 9});
    cout << "A* hacia un vertice aislado, encontrado: " << AStarSearch(city, 1, 99).found << endl;
    city.addEdge(99, 1, -1);
    try {
        AStarSearch(city, 1, 14);
    } catch (const domain_error &e) {
        cout << "Error esperado: " << e.what() << endl;
    }
}

void DemoGraphConcurrency() {
    cout << "\n";
    PrintColored(cout, "Concurrencia en Graph: escritores agregan y quitan, lectores ejecutan BFS", Color::Yellow);
    UndirectedGraph<TX> graph;
    graph.addVertex(0, 0);

    const Ref PerThread = 200;
    atomic<bool>   writing{true};
    atomic<size_t> searches{0};

    vector<thread> readers;
    for (TX r = 0; r < NThreads; ++r) {
        readers.emplace_back([&] {
            while (writing.load()) {
                auto result = BreadthFirstSearch(graph, 0);
                (void)result;
                searches.fetch_add(1);
            }
        });
    }

    vector<thread> writers;
    for (TX w = 0; w < NThreads; ++w) {
        writers.emplace_back([&, w] {
            const Ref base = 1 + Ref(w) * PerThread;
            for (Ref i = 0; i < PerThread; ++i) {
                graph.addVertex(TX(base + i), base + i);
                graph.addEdge(0, base + i, 1.0);              // todos conectados al vertice 0
                if (i > 0) graph.addEdge(base + i - 1, base + i, 1.0);
            }
            for (Ref i = 1; i < PerThread; i += 2)            // se quitan los impares
                graph.removeVertex(base + i);
        });
    }

    for (auto &writer : writers) writer.join();
    writing.store(false);
    for (auto &reader : readers) reader.join();

    const size_t expectedVertices = 1 + size_t(NThreads) * size_t(PerThread / 2);
    const size_t expectedEdges    = size_t(NThreads) * size_t(PerThread / 2);  // solo quedan las aristas al 0
    auto reach = BreadthFirstSearch(graph, 0);
    cout << NThreads << " escritores y " << NThreads << " lectores, " << searches.load() << " BFS concurrentes" << endl;
    cout << "Vertices " << graph.vertexCount() << " (esperado " << expectedVertices << "), aristas "
         << graph.edgeCount() << " (esperado " << expectedEdges << "), alcanzables desde 0: "
         << reach.order.size() << ", valido: " << boolalpha << graph.isValid() << endl;
}

void DemoGraphVTK() {
    cout << "\n";
    PrintColored(cout, "Visualizacion de grafos con VTK", Color::Yellow);
#ifdef AED_WITH_VTK
    const bool interactive = VtkInteractiveRequested();
    auto options = [&](const string &title, const string &png, bool labels, bool weights) {
        GraphViewOptions o;
        o.title = title;
        o.pngPath = png;
        o.interactive = interactive;
        o.showLabels = labels;
        o.showWeights = weights;
        o.msPerStep = 120;
        return o;
    };

    CityGraph city = BuildCityGraph();
    ShowGraph(city, options("Distritos de Lima (posiciones ilustrativas, pesos en km)", "graph.png", true, true));
    auto courses = BuildCourseGraph();
    ShowGraph(courses, options("Grafo dirigido de prerrequisitos (layout automatico)", "graph_directed.png", true, false));

    auto lima = VisualizeAStar(city, 1, 14, options("A* Callao -> La Molina", "graph_astar_lima.png", true, true));
    cout << "A* en el mapa: " << PathText(city, lima.path) << " (costo " << lima.cost << ")" << endl;

    GridGraph grid = BuildGridGraph();
    const Ref start = 1 * GridWidth + 1, goal = (GridHeight - 2) * GridWidth + (GridWidth - 2);
    auto bfs   = VisualizeBFS(grid, start, goal, options("BFS en una grilla con paredes", "graph_bfs.png", false, false));
    auto dfs   = VisualizeDFS(grid, start, goal, options("DFS en una grilla con paredes", "graph_dfs.png", false, false));
    auto astar = VisualizeAStar(grid, start, goal, options("A* (euclidiana) en una grilla con paredes", "graph_astar.png", false, false));
    cout << "Grilla: BFS expande " << bfs.expanded << ", DFS " << dfs.expanded << ", A* " << astar.expanded << endl;

    cout << "Imagenes generadas: graph.png, graph_directed.png, graph_astar_lima.png, graph_bfs.png, graph_dfs.png, graph_astar.png" << endl;
    if (!interactive)
        cout << "Para ver las animaciones paso a paso: AED_VTK_INTERACTIVE=1 ./build/main" << endl;
#else
    cout << "VTK no disponible en este build. Compile con CMake (make cmake) para generar las imagenes." << endl;
#endif
}
