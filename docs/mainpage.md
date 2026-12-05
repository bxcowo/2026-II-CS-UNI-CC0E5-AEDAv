# Arboles paginados: B, B+ y R-tree {#mainpage}

Esta documentacion cubre los arboles paginados del repositorio:

- el **arbol B** (BaseBTree),
- el **arbol B+** (BaseBPlusTree)
- y el **R-tree** (BaseRTree).

Los tres comparten la base BasePagedTree. Esa base aporta tres cosas comunes:

- persistencia binaria,
- concurrencia lectores/escritor,
- impresion y visualizacion.

## Jerarquia

```
GeneralContainer<Traits, Mixins...>
  └── BasePagedTree<Traits, Mixins...>      estado, locks, persistencia, PrintVertical
        ├── BaseBTree        (BTreePage)    claves en todas las paginas
        ├── BaseBPlusTree    (BPlusPage)    elementos solo en hojas enlazadas
        └── BaseRTree        (RTreePage)    rectangulos y MBR (Guttman, 1984)

KeyedPage<Derived, T>  (CRTP: busqueda binaria, insertAt/eraseAt, rotaciones, fusion)
  ├── BTreePage<T>
  └── BPlusPage<T>     + m_prev / m_next y splitLeaf() (copy-up)
```

Cada arbol se configura con un *traits*, como el resto del repositorio. El
traits define el tipo de pagina, el iterador y el comparador. Por ejemplo:

- BTreeAscTraits y BTreeDescTraits,
- BPlusTreeAscTraits y BPlusTreeDescTraits,
- RTreeTraits<T, Dim, Split>.

## Arbol B+

- Las paginas internas solo guardan **separadores**, que son copias usadas para guiar la busqueda.
- Los elementos viven en las hojas, que forman una lista doblemente enlazada.
- Al partir una **hoja**, el separador se **copia** hacia arriba (*copy-up*). Al
  partir una **pagina interna**, la mediana **sube** y deja ese nivel (*push-up*).
- La consulta `range(lo, hi, f)` cuesta O(log n + k) porque recorre la lista de hojas.
- Admite duplicados. Las claves del hijo `i` cumplen `sep[i-1] <= k <= sep[i]`.

## R-tree

El R-tree implementa los algoritmos del articulo de Guttman:

- **ChooseLeaf**: baja por el hijo cuyo MBR necesita la menor ampliacion (desempate: menor area).
- **SplitNode**, con dos politicas intercambiables:
  - QuadraticSplit, O(M^2): PickSeeds por el area desperdiciada y PickNext por la mayor preferencia;
  - LinearSplit, O(M·Dim): seeds por la separacion normalizada.
- **AdjustTree**: ajusta los MBR hacia la raiz y propaga los splits.
- **Delete / CondenseTree**: las paginas con menos de `m` entradas se eliminan
  y sus entradas se **reinsertan en su nivel original**.

El valor de `m` es `ceil(0.4 M)`, acotado a `M/2`. El arbol es N-dimensional:
Rect<T, Dim> funciona en 2D, 3D o mas dimensiones.

## Concurrencia

Hay dos mutex:

- el `recursive_mutex` de ContainerCore, que usan los mixins al recorrer el contenedor;
- un `std::shared_mutex`, que separa a los lectores de los escritores.

Los lectores (`find`, `range`, `search`, `size`, `saveBinary`, ...) pueden
ejecutarse en paralelo. Los escritores toman primero el mutex recursivo y luego
el exclusivo, siempre en ese orden, lo que evita interbloqueos.

Ademas, un escritor que espera tiene **preferencia** sobre los lectores nuevos.
Sin esa regla, el `shared_mutex` de glibc, que favorece a los lectores, podria
dejar al escritor esperando indefinidamente.

La demo `DemoTreeConcurrency` ejecuta 5 escritores y 5 lectores sobre cada
arbol. Se valida con ThreadSanitizer (`cmake -DAED_TSAN=ON`).

## Persistencia

- **Texto**: `operator<<` / `operator>>` con el formato `[(valor,ref),...]` que
  usa todo el repositorio. Al leer se reinsertan los elementos, asi que la forma del arbol puede cambiar.
- **Binario**: `saveBinary(os)` / `loadBinary(is)`, en preorden. Conserva la forma exacta del arbol.
  - La cabecera tiene una etiqueta por tipo de arbol (`BTR1`, `BPT1`, `RTR1`), la version, el orden, el numero de elementos y `sizeof(value_type)`.
  - Si el archivo no corresponde, esta truncado o no cumple las invariantes, se lanza `std::runtime_error` y el arbol queda intacto.
  - El formato usa el *endianness* de la maquina que lo escribe.

## Visualizacion con VTK

utilities/vtkviewer.h se compila solo con `AED_WITH_VTK`. CMake lo define
cuando encuentra VTK 9. Ofrece dos visores:

- ShowTreeGraph(): dibuja cualquier arbol paginado como grafo nodo-enlace. En el B+ tambien dibuja la lista de hojas.
- ShowRTreeBoxes(): dibuja los objetos y los MBR por nivel, en 2D o en 3D.

\image html btree.png "Arbol B de orden 3 con 1..20"
\image html bplustree.png "Arbol B+ de orden 4 con 1..20; en rojo, la lista de hojas"
\image html rtree.png "R-tree 2D (M = 5): objetos y MBR por nivel"
\image html rtree_graph.png "Paginas de un R-tree 2D (M = 4)"
\image html rtree3d.png "R-tree 3D (M = 5)"

## Compilar y ejecutar

| Comando | Que hace |
|---|---|
| `make` / `make run` | Compila con g++, sin VTK, y ejecuta las demos |
| `make cmake` | Compila con CMake en `build/`, con VTK si esta disponible |
| `make vtk` | Compila con CMake y ejecuta `build/main` (genera los PNG) |
| `AED_VTK_INTERACTIVE=1 ./build/main` | Abre ademas las ventanas interactivas de VTK |
| `xvfb-run -a ./build/main` | Genera los PNG sin pantalla |
| `make docs` | Genera esta documentacion en `docs/html` |

## Referencias

- A. Guttman, *R-Trees: A Dynamic Index Structure for Spatial Searching*, SIGMOD 1984, pp. 47-57.
- D. Comer, *The Ubiquitous B-Tree*, ACM Computing Surveys 11(2), 1979 (seccion sobre B+).
- N. Beckmann, H.-P. Kriegel, R. Schneider, B. Seeger, *The R\*-tree*, SIGMOD 1990. Es la referencia del valor de `m` y queda como trabajo futuro: reinsercion forzada.
- P. Lehman, S. B. Yao, *Efficient Locking for Concurrent Operations on B-Trees*, ACM TODS 6(4), 1981. Es una alternativa de concurrencia fina que no se implementa aqui.
