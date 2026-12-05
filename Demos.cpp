#include <iostream>
#include <fstream> // ofstream para escribir en archivo
#include <string>
#include <thread>
#include <vector>
#include <initializer_list>
#include <stdexcept>
#include <utility>
#include <sstream>
#include <unordered_map>
#include "foreach.h"
#include "containers/vector.h"
#include "containers/linkedlist.h"
#include "containers/doublelinkedlist.h"
#include "containers/circularlinkedlist.h"
#include "containers/circulardoublelinkedlist.h"
#include "containers/Heap.h"
#include "containers/binarytree.h"
#include "containers/avltree.h"
#include "containers/map.h"
#include "containers/merkletree.h"
#include "containers/btree.h"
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

    {
        ofstream out(filename, ios::trunc);
        tree.save(out);
    }

    cout << "Arbol tras insertar:" << endl;
    tree.PrintVertical();

    // Recorrido in-order
    TestTraversal(tree);

    tree.ApplyFunction(AddOne);
    cout << "Arbol tras usar AddOne: " << tree << endl;
    tree.PrintVertical();

    tree.ApplyFunction(AddX<TX>, TX(10));
    cout << "Arbol tras usar AddX(10): " << tree << endl;
    tree.PrintVertical();

    tree.clear();
    cout << "Arbol luego de usar clear: " << tree << endl;

    // Lectura
    TreeContainer new_tree;
    ifstream in(filename);
    in >> new_tree;
    in.close();
    cout << "Arbol leido desde archivo: " << new_tree << endl;
    new_tree.PrintVertical();

    tree = new_tree;
    cout << "Arbol tras operator=: " << tree << endl;
    tree.PrintVertical();

    // Eliminacion: nodo sin hijos
    tree.remove(10);
    cout << "Arbol tras eliminar 10 (sin hijos): " << tree << endl;
    tree.PrintVertical();

    // Eliminacion: nodo con un hijo
    tree.remove(20);
    cout << "Arbol tras eliminar 20 (un hijo): " << tree << endl;
    tree.PrintVertical();

    // Eliminacion: raiz con dos hijos
    tree.remove(50);
    cout << "Arbol tras eliminar 50 (dos hijos): " << tree << endl;
    tree.PrintVertical();

    // Eliminacion: valor inexistente
    try {
        tree.remove(999);
    } catch (const out_of_range &e) {
        cout << "Error esperado: " << e.what() << endl;
    }
}

void DemoBinaryTree() {
    cout << "\n";
    PrintColored(cout, "Pruebas para BinaryTree ascendente", Color::Yellow);
    BinaryTree<BinaryTreeAscTraits<TX>> asc_tree;
    TestBinaryTree(asc_tree, "binarytree_asc.txt");

    cout << "\n";
    PrintColored(cout, "Pruebas para BinaryTree descendente", Color::Yellow);
    BinaryTree<BinaryTreeDescTraits<TX>> desc_tree;
    TestBinaryTree(desc_tree, "binarytree_desc.txt");
}

template <typename TreeContainer>
void PrintAVLStatus(const TreeContainer &tree) {
    cout << "Altura: " << tree.height()
         << ", balanceado: " << boolalpha << tree.isBalanced() << endl;
}

template <typename TreeContainer>
void TestAVLInsertion(initializer_list<TX> values) {
    TreeContainer tree;
    cout << "Insertando:";
    for (TX value : values) {
        cout << " " << value;
        tree.insert(value, Ref(value));
    }
    cout << endl;

    tree.PrintVertical();
    PrintAVLStatus(tree);
}

template <typename TreeContainer>
void TestAVLTree(TreeContainer &tree, const string &filename) {
    // Pruebas generales: persistencia, recorridos, copia y eliminacion
    TestBinaryTree(tree, filename);

    // Los cuatro casos de rotacion
    cout << "\nCasos de rotacion:" << endl;
    TestAVLInsertion<TreeContainer>({10, 20, 30});
    TestAVLInsertion<TreeContainer>({30, 20, 10});
    TestAVLInsertion<TreeContainer>({30, 10, 20});
    TestAVLInsertion<TreeContainer>({10, 30, 20});

    // Insercion secuencial: en un arbol binario formaria una diagonal
    TreeContainer sequential;
    for (TX value = 1; value <= 7; ++value)
        sequential.insert(value, Ref(value));

    cout << "\nInsercion secuencial del 1 al 7: " << sequential << endl;
    sequential.PrintVertical();
    PrintAVLStatus(sequential);

    // Copia y movimiento
    TreeContainer copied(sequential);
    cout << "\nCopia: " << copied << endl;
    copied.PrintVertical();
    PrintAVLStatus(copied);

    TreeContainer moved(std::move(copied));
    cout << "\nTras mover la copia: " << moved << endl;
    moved.PrintVertical();
    PrintAVLStatus(moved);

    // Las eliminaciones vacian un lado y fuerzan una rotacion
    moved.remove(1);
    moved.remove(3);
    moved.remove(2);
    cout << "\nTras eliminar 1, 3 y 2: " << moved << endl;
    moved.PrintVertical();
    PrintAVLStatus(moved);

    // Prueba de carga
    TreeContainer large;
    for (TX value = 1; value <= 1000; ++value)
        large.insert(value, Ref(value));

    cout << "\n1000 nodos insertados" << endl;
    PrintAVLStatus(large);

    for (TX value = 2; value <= 1000; value += 2)
        large.remove(value);

    cout << "Tras eliminar los pares, nodos: " << large.size() << endl;
    PrintAVLStatus(large);

    // Eliminar un valor inexistente
    try {
        large.remove(9999);
    } catch (const out_of_range &e) {
        cout << "Error esperado: " << e.what() << endl;
    }
}

void DemoAVLTree() {
    cout << "\n";
    PrintColored(cout, "Pruebas para AVLTree ascendente", Color::Yellow);
    AVLTree<AVLTreeAscTraits<TX>> asc_tree;
    TestAVLTree(asc_tree, "avltree_asc.txt");

    cout << "\n";
    PrintColored(cout, "Pruebas para AVLTree descendente", Color::Yellow);
    AVLTree<AVLTreeDescTraits<TX>> desc_tree;
    TestAVLTree(desc_tree, "avltree_desc.txt");
}

template <typename MapContainer>
void PrintMapLookup(const MapContainer &dict, const typename MapContainer::Key &key) {
    cout << "contains(" << key << "): " << boolalpha << dict.contains(key);
    if (auto value = dict.get(key)){
        cout << ", get: " << *value;
    }
    cout << ", size: " << dict.size() << endl;
}

template <typename MapContainer>
void PrintMapKeys(const MapContainer &dict) {
    cout << "Claves ascendentes:";
    for (auto &node : dict){
        cout << " " << node.value().key();
    }
    cout << endl;

    cout << "Claves descendentes:";
    for (auto it = dict.rbegin(); it != dict.rend(); ++it){
        cout << " " << (*it).value().key();
    }
    cout << endl;
}

template <typename MapContainer>
void TestMap(initializer_list<pair<typename MapContainer::Key, typename MapContainer::Value>> entries,
             const typename MapContainer::Key &newKey,
             const typename MapContainer::Value &newValue,
             const string &filename) {
    using Entry = typename MapContainer::value_type;
    const auto &firstKey = entries.begin()->first;

    MapContainer dict(entries);
    cout << "Construido con lista de inicializacion: " << dict << endl;
    PrintMapKeys(dict);

    // operator[]: crea el nodo con Value{} si la clave no existe
    PrintMapLookup(dict, newKey);
    dict[newKey];
    cout << "Tras dict[" << newKey << "]: " << dict << endl;
    dict[newKey] = newValue;
    cout << "Tras dict[" << newKey << "] = " << newValue << ": " << dict << endl;
    PrintMapLookup(dict, newKey);

    // push_back: reemplaza el valor si la clave ya existe
    dict.push_back(Entry(firstKey, newValue));
    cout << "Tras push_back(" << firstKey << ", " << newValue << "): " << dict << endl;
    cout << "at(" << firstKey << "): " << dict.at(firstKey) << endl;

    // Persistencia
    {
        ofstream out(filename, ios::trunc);
        out << dict;
    }
    MapContainer loaded;
    ifstream in(filename);
    in >> loaded;
    cout << "Leido desde " << filename << ": " << loaded << endl;

    // Copia y movimiento
    MapContainer copied(loaded);
    MapContainer moved(std::move(copied));
    cout << "Copia movida: " << moved << ", origen tras mover: " << copied << endl;

    // Borrado
    cout << "erase(" << newKey << "): " << boolalpha << moved.erase(newKey) << ", de nuevo: " << moved.erase(newKey) << endl;
    cout << "Tras erase: " << moved << endl;
    try {
        moved.at(newKey);
    } catch (const out_of_range &e) {
        cout << "Error esperado: " << e.what() << endl;
    }

    moved.clear();
    cout << "Tras clear: " << moved << ", empty: " << boolalpha << moved.empty() << endl;
}


void DemoMap() {
    cout << "\n";
    PrintColored(cout, "Pruebas para Map<string, int>", Color::Yellow);
    TestMap<Map<string, int>>({{"pera", 3}, {"manzana", 5}, {"uva", 12}, {"kiwi", 7}}, "mango", 9, "map_str_int.txt");

    cout << "\n";
    PrintColored(cout, "Pruebas para Map<int, string>", Color::Yellow);
    TestMap<Map<int, string>>({{50, "cincuenta"}, {20, "veinte"}, {80, "ochenta"}, {10, "diez"}}, 30, "treinta y uno", "map_int_str.txt");
}

// ---------------------------------------------------------------------------
// Merkle Tree (Merkle-AVL)
// ---------------------------------------------------------------------------

template <typename T>
string ToText(const T &value) {
    ostringstream text;
    text << value;
    return text.str();
}

// Oráculo: la raíz incremental (caché) debe coincidir con el recálculo completo
template <typename MerkleContainer>
typename MerkleContainer::Digest CheckMerkle(const MerkleContainer &tree, const string &label) {
    const auto root = tree.rootHash();
    const bool ok = tree.verify();
    cout << label << " -> raiz: " << MerkleContainer::toHex(root)
         << ", verify: " << boolalpha << ok << endl;
    if (!ok)
        throw logic_error("Merkle: la raiz incremental no coincide con el recalculo (" + label + ")");
    return root;
}

template <typename MapContainer>
void PrintMerkleProofs(const MapContainer &dict) {
    const auto root = dict.rootHash();
    cout << "Pruebas de inclusion:";
    for (auto &node : dict) {
        const auto &entry = node.getValue();
        const auto proof = dict.proof(entry.key());
        cout << " " << entry.key() << "(" << proof.path.size() << " pasos)="
             << boolalpha << MapContainer::verifyProof(root, entry.key(), entry.value(), proof);
    }
    cout << endl;
}

template <typename MapContainer>
void TestMerkleMap(initializer_list<pair<typename MapContainer::Key, typename MapContainer::Value>> entries,
                   const typename MapContainer::Key &newKey,
                   const typename MapContainer::Value &newValue,
                   const string &filename) {
    using Entry = typename MapContainer::value_type;
    const auto &firstKey   = entries.begin()->first;
    const auto &firstValue = entries.begin()->second;

    MapContainer dict(entries);
    cout << "Construido con lista de inicializacion: " << dict << endl;
    dict.PrintVertical();
    const auto original = CheckMerkle(dict, "Inicial");
    cout << "Altura: " << dict.height() << ", balanceado: " << boolalpha << dict.isBalanced() << endl;

    // Pruebas de inclusión válidas y alteradas
    PrintMerkleProofs(dict);
    auto proof = dict.proof(firstKey);
    cout << "Proof de " << firstKey << " con valor falso (" << newValue << "): "
         << boolalpha << MapContainer::verifyProof(original, firstKey, newValue, proof) << endl;
    if (!proof.path.empty()) proof.path.front().sibling ^= 1;
    else proof.left ^= 1;
    cout << "Proof de " << firstKey << " con un hash alterado: "
         << boolalpha << MapContainer::verifyProof(original, firstKey, firstValue, proof) << endl;
    try {
        dict.proof(newKey);
    } catch (const out_of_range &e) {
        cout << "Error esperado: " << e.what() << endl;
    }

    // Modificar un valor existente cambia la raíz; restaurarlo la recupera
    dict[firstKey] = newValue;
    const auto modified = CheckMerkle(dict, "Tras dict[" + ToText(firstKey) + "] = " + ToText(newValue));
    cout << "La raiz cambio: " << boolalpha << (modified != original) << endl;
    dict.push_back(Entry(firstKey, firstValue));
    const auto restored = CheckMerkle(dict, "Tras push_back(" + ToText(firstKey) + ", " + ToText(firstValue) + ")");
    cout << "Se recupera la raiz original: " << boolalpha << (restored == original) << endl;
    dict.at(firstKey) = newValue;
    const auto viaAt = CheckMerkle(dict, "Tras at(" + ToText(firstKey) + ") = " + ToText(newValue));
    cout << "Igual que con operator[]: " << boolalpha << (viaAt == modified) << endl;
    dict.at(firstKey) = firstValue;
    CheckMerkle(dict, "Tras restaurar con at()");

    // Insertar una clave nueva
    dict[newKey] = newValue;
    cout << "Tras dict[" << newKey << "] = " << newValue << ":" << endl;
    dict.PrintVertical();
    const auto withNew = CheckMerkle(dict, "Con clave nueva");
    PrintMerkleProofs(dict);

    // Copia (estructural) y movimiento
    MapContainer copied(dict);
    cout << "Copia:" << endl;
    copied.PrintVertical();
    const auto copiedRoot = CheckMerkle(copied, "Copia");
    cout << "Misma raiz que el original: " << boolalpha << (copiedRoot == withNew) << endl;
    MapContainer moved(std::move(copied));
    const auto movedRoot = CheckMerkle(moved, "Movida");
    cout << "Misma raiz tras mover: " << boolalpha << (movedRoot == withNew)
         << ", origen tras mover: " << copied << " raiz " << MapContainer::toHex(copied.rootHash()) << endl;

    // Persistencia: el contenido coincide, la forma (y raíz) puede no coincidir
    {
        ofstream out(filename, ios::trunc);
        out << dict;
    }
    MapContainer loaded;
    ifstream in(filename);
    in >> loaded;
    cout << "Leido desde " << filename << ": " << loaded << endl;
    loaded.PrintVertical();
    const auto loadedRoot = CheckMerkle(loaded, "Leido");
    cout << "Mismo contenido: " << boolalpha << (ToText(loaded) == ToText(dict))
         << ", misma raiz: " << (loadedRoot == withNew)
         << " (la raiz depende de la forma del AVL, no solo del contenido)" << endl;

    // Borrado
    cout << "erase(" << newKey << "): " << boolalpha << dict.erase(newKey) << endl;
    dict.PrintVertical();
    CheckMerkle(dict, "Tras erase");
    PrintMerkleProofs(dict);

    dict.clear();
    cout << "Tras clear: " << dict << ", raiz: " << MapContainer::toHex(dict.rootHash())
         << ", verify: " << boolalpha << dict.verify() << endl;
}

template <typename TreeContainer>
void TestMerkleInsertion(initializer_list<TX> values) {
    TreeContainer tree;
    cout << "Insertando:";
    for (TX value : values) {
        cout << " " << value;
        tree.insert(value, Ref(value));
    }
    cout << endl;
    tree.PrintVertical();
    CheckMerkle(tree, "Rotacion");
}

template <typename TreeContainer>
void TestMerkleAVLTree(const string &filename) {
    // Los cuatro casos de rotación
    cout << "Casos de rotacion:" << endl;
    TestMerkleInsertion<TreeContainer>({10, 20, 30});
    TestMerkleInsertion<TreeContainer>({30, 20, 10});
    TestMerkleInsertion<TreeContainer>({30, 10, 20});
    TestMerkleInsertion<TreeContainer>({10, 30, 20});

    TreeContainer tree;
    for (TX value = 1; value <= 7; ++value)
        tree.insert(value, Ref(value));
    cout << "\nInsercion secuencial del 1 al 7:" << endl;
    tree.PrintVertical();
    const auto root = CheckMerkle(tree, "1..7");

    const auto proof = tree.proof(5);
    cout << "Proof de 5: " << boolalpha << TreeContainer::verifyProof(root, 5, proof)
         << ", con valor 6: " << TreeContainer::verifyProof(root, 6, proof) << endl;

    // Copia estructural, movimiento y persistencia
    TreeContainer copied(tree);
    const auto copiedRoot = CheckMerkle(copied, "Copia");
    cout << "Misma raiz que el original: " << boolalpha << (copiedRoot == root) << endl;
    TreeContainer moved(std::move(copied));
    const auto movedRoot = CheckMerkle(moved, "Movida");
    cout << "Misma raiz tras mover: " << boolalpha << (movedRoot == root)
         << ", origen tras mover: " << copied << endl;
    {
        ofstream out(filename, ios::trunc);
        out << tree;
    }
    TreeContainer loaded;
    ifstream in(filename);
    in >> loaded;
    cout << "Leido desde " << filename << ": " << loaded << endl;
    loaded.PrintVertical();
    const auto loadedRoot = CheckMerkle(loaded, "Leido");
    cout << "Misma raiz tras leer: " << boolalpha << (loadedRoot == root) << endl;

    // Eliminaciones que fuerzan rotaciones
    tree.remove(1);
    tree.remove(3);
    tree.remove(2);
    cout << "Tras eliminar 1, 3 y 2:" << endl;
    tree.PrintVertical();
    CheckMerkle(tree, "Tras eliminar");

    // Modificación sin pasar por el contenedor: verify() la detecta
    tree.ApplyFunction(AddOne);
    cout << "Tras ApplyFunction(AddOne) (sin invalidar la cache): verify = "
         << boolalpha << tree.verify() << endl;

    // Prueba de carga con el oráculo tras cada mutación
    TreeContainer large;
    bool consistent = true;
    for (TX value = 1; value <= 1000; ++value) {
        large.insert(value, Ref(value));
        consistent = consistent && large.verify();
    }
    for (TX value = 2; value <= 1000; value += 2) {
        large.remove(value);
        consistent = consistent && large.verify();
    }
    cout << "\n1000 inserciones y 500 eliminaciones, nodos: " << large.size()
         << ", altura: " << large.height()
         << ", balanceado: " << boolalpha << large.isBalanced()
         << ", raiz consistente en cada paso: " << consistent << endl;
    CheckMerkle(large, "Carga");
}

void DemoMerkleTree() {
    cout << "\n";
    PrintColored(cout, "Pruebas para MerkleAVLTree ascendente", Color::Yellow);
    TestMerkleAVLTree<AscendingMerkleAVLTree<TX>>("merkletree_asc.txt");

    cout << "\n";
    PrintColored(cout, "Pruebas para MerkleAVLTree descendente", Color::Yellow);
    TestMerkleAVLTree<DescendingMerkleAVLTree<TX>>("merkletree_desc.txt");

    cout << "\n";
    PrintColored(cout, "Pruebas para MerkleMap<string, int>", Color::Yellow);
    TestMerkleMap<MerkleMap<string, int>>({{"pera", 3}, {"manzana", 5}, {"uva", 12}, {"kiwi", 7}}, "mango", 9, "merkle_str_int.txt");

    cout << "\n";
    PrintColored(cout, "Pruebas para MerkleMap<int, string>", Color::Yellow);
    TestMerkleMap<MerkleMap<int, string>>({{50, "cincuenta"}, {20, "veinte"}, {80, "ochenta"}, {10, "diez"}}, 30, "treinta", "merkle_int_str.txt");
}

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
void TestBTree(TreeContainer &tree, const string &filename) {
    ofstream(filename, ios::trunc).close();

    const vector<pair<TX, Ref>> values = {
        {8, 18}, {3, 13}, {10, 20}, {1, 11}, {6, 16},
        {14, 24}, {4, 14}, {7, 17}, {13, 23}
    };

    // Pruebas de insercion y persistencia
    TestContainer(tree, values, filename);

    {
        ofstream out(filename, ios::trunc);
        tree.save(out);
    }

    cout << "Arbol tras insertar:" << endl;
    tree.PrintVertical();
    PrintBTreeStatus(tree);

    // Recorrido en orden, inverso y FirstThat
    TestTraversal(tree);

    tree.ApplyFunction(AddOne);
    cout << "Arbol tras usar AddOne: " << tree << endl;

    tree.ApplyFunction(AddX<TX>, TX(10));
    cout << "Arbol tras usar AddX(10): " << tree << endl;
    tree.PrintVertical();

    tree.clear();
    cout << "Arbol luego de usar clear: " << tree << endl;

    // Lectura (con otro orden para ver que el archivo no depende de la forma)
    TreeContainer new_tree(4);
    ifstream in(filename);
    in >> new_tree;
    in.close();
    cout << "Arbol leido desde archivo (orden 4): " << new_tree << endl;
    new_tree.PrintVertical();
    PrintBTreeStatus(new_tree);

    tree = new_tree;
    cout << "Arbol tras operator=: " << tree << endl;
    PrintBTreeStatus(tree);

    TestBTreeOrders<TreeContainer>(values);
    TestBTreeDuplicates<TreeContainer>();

    // Eliminaciones sobre un arbol de orden 3 con 1..9
    TreeContainer removal(3);
    for (TX value = 1; value <= 9; ++value)
        removal.insert(value, Ref(value));

    cout << "\nArbol de orden 3 con 1..9:" << endl;
    removal.PrintVertical();

    removal.remove(9);
    cout << "Tras eliminar 9 (hoja):" << endl;
    removal.PrintVertical();
    PrintBTreeStatus(removal);

    TX rootKey = removal.GetRoot()->m_keys[0].getValue();
    removal.remove(rootKey);
    cout << "Tras eliminar " << rootKey << " (clave de la raiz, sube el sucesor):" << endl;
    removal.PrintVertical();
    PrintBTreeStatus(removal);

    removal.remove(1);
    removal.remove(2);
    cout << "Tras eliminar 1 y 2 (prestamos y fusiones):" << endl;
    removal.PrintVertical();
    PrintBTreeStatus(removal);

    try {
        removal.remove(999);
    } catch (const out_of_range &e) {
        cout << "Error esperado: " << e.what() << endl;
    }

    // Copia y movimiento
    TreeContainer copied(removal);
    copied.insert(20, 20);
    cout << "\nCopia con 20 agregado: " << copied << endl;
    cout << "Original sin cambios:  " << removal << endl;

    TreeContainer moved(std::move(copied));
    cout << "Tras mover la copia: " << moved << endl;
    cout << "Copia tras el move, vacia: " << boolalpha << copied.empty() << endl;
    PrintBTreeStatus(moved);

    // Prueba de carga
    TreeContainer large(5);
    for (TX value = 1; value <= 1000; ++value)
        large.insert(value, Ref(value));

    cout << "\n1000 claves insertadas" << endl;
    PrintBTreeStatus(large);

    for (TX value = 2; value <= 1000; value += 2)
        large.remove(value);

    cout << "Tras eliminar los pares" << endl;
    PrintBTreeStatus(large);

    while (!large.empty())
        large.remove((*large.begin()).getValue());
    cout << "Tras vaciarlo eliminando el minimo: ";
    PrintBTreeStatus(large);

    // Arbol vacio
    TreeContainer empty_tree;
    cout << "\nArbol vacio: " << empty_tree
         << ", begin() == end(): " << (empty_tree.begin() == empty_tree.end()) << endl;
}

void DemoBTree() {
    cout << "\n";
    PrintColored(cout, "Pruebas para BTree ascendente", Color::Yellow);
    BTree<BTreeAscTraits<TX>> asc_tree;
    TestBTree(asc_tree, "btree_asc.txt");

    cout << "\n";
    PrintColored(cout, "Pruebas para BTree descendente", Color::Yellow);
    BTree<BTreeDescTraits<TX>> desc_tree;
    TestBTree(desc_tree, "btree_desc.txt");
}
