#ifndef __GRAPHVIEWER_H__
#define __GRAPHVIEWER_H__

/**
 * @file graphviewer.h
 * @brief Visualizacion VTK de grafos y animacion de BFS, DFS y A*.
 * @ingroup visualization
 *
 * Solo se compila si se define @c AED_WITH_VTK. Los algoritmos de
 * graphsearch.h no dependen de este archivo: aqui solo se dibuja el grafo y se
 * reproducen los eventos que ellos emiten.
 */

#ifdef AED_WITH_VTK

#include <algorithm>
#include <array>
#include <cmath>
#include <iomanip>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <vtkActor.h>
#include <vtkActor2D.h>
#include <vtkCallbackCommand.h>
#include <vtkCellArray.h>
#include <vtkCellData.h>
#include <vtkConeSource.h>
#include <vtkDoubleArray.h>
#include <vtkFast2DLayoutStrategy.h>
#include <vtkGlyph3D.h>
#include <vtkGraphLayout.h>
#include <vtkIntArray.h>
#include <vtkLabeledDataMapper.h>
#include <vtkLookupTable.h>
#include <vtkMutableUndirectedGraph.h>
#include <vtkPointData.h>
#include <vtkPoints.h>
#include <vtkPolyData.h>
#include <vtkPolyDataMapper.h>
#include <vtkProperty.h>
#include <vtkRenderWindow.h>
#include <vtkRenderWindowInteractor.h>
#include <vtkRenderer.h>
#include <vtkSphereSource.h>
#include <vtkStringArray.h>
#include <vtkTextActor.h>
#include <vtkTextProperty.h>

#include "vtkviewer.h"
#include "../containers/graphsearch.h"

/**
 * @brief Opciones del visor de grafos.
 * @ingroup visualization
 */
struct GraphViewOptions : VtkViewOptions {
    bool showLabels  = true;   ///< Mostrar el valor de cada vertice.
    bool showWeights = true;   ///< Mostrar el peso de cada arista.
    Millis msPerStep = 250;    ///< Milisegundos por evento en la animacion.
};

/**
 * @brief Estado de un vertice durante la animacion de una busqueda.
 * @ingroup visualization
 */
enum class GraphVertexState : VtkInt {
    Unvisited = 0,  ///< Gris: aun no alcanzado.
    Frontier  = 1,  ///< Amarillo: en la frontera (cola, pila o cola de prioridad).
    Current   = 2,  ///< Rojo: el que se esta expandiendo.
    Closed    = 3,  ///< Azul: ya expandido.
    Path      = 4   ///< Verde: forma parte del camino final.
};

/**
 * @brief Estado de una arista durante la animacion.
 * @ingroup visualization
 */
enum class GraphEdgeState : VtkInt {
    Normal = 0,  ///< Gris.
    Tree   = 1,  ///< Naranja: arista por la que se alcanzo un vertice (arbol de busqueda).
    Path   = 2   ///< Verde: arista del camino final.
};

namespace graphviewer_detail {

/// Colores RGB de cada GraphVertexState.
inline const std::array<std::array<Real, 3>, 5>& VertexColors() {
    static const std::array<std::array<Real, 3>, 5> kColors = {{
        {{0.78, 0.78, 0.78}}, {{0.98, 0.78, 0.10}}, {{0.90, 0.25, 0.20}},
        {{0.20, 0.45, 0.78}}, {{0.15, 0.68, 0.35}},
    }};
    return kColors;
}

/// Colores RGB de cada GraphEdgeState.
inline const std::array<std::array<Real, 3>, 3>& EdgeColors() {
    static const std::array<std::array<Real, 3>, 3> kColors = {{
        {{0.70, 0.70, 0.70}}, {{0.95, 0.58, 0.12}}, {{0.15, 0.68, 0.35}},
    }};
    return kColors;
}

/// Tabla de colores categorica para estados 0..n-1.
template <size_t N>
vtkSmartPointer<vtkLookupTable> MakeLookupTable(const std::array<std::array<Real, 3>, N>& colors) {
    auto table = vtkSmartPointer<vtkLookupTable>::New();
    table->SetNumberOfTableValues(vtkIdType(N));
    table->SetRange(0, Real(N - 1));
    for (size_t i = 0; i < N; ++i)
        table->SetTableValue(vtkIdType(i), colors[i][0], colors[i][1], colors[i][2]);
    table->Build();
    return table;
}

/**
 * @brief Escena VTK de un grafo: geometria, estados y ventana.
 *
 * Los estados de vertices y aristas son arreglos de enteros asociados a la
 * geometria; cambiar un valor y llamar a modified() recolorea la escena.
 */
struct GraphScene {
    std::map<Ref, vtkIdType>                 vertexId;    ///< Ref -> indice de punto.
    std::map<std::pair<Ref, Ref>, vtkIdType> edgeId;      ///< (u, v) -> indice de celda.
    std::map<Ref, vtkIdType>                 treeEdge;    ///< Arista del arbol que llega a cada vertice.
    std::map<Ref, std::string>               labels;      ///< Texto de cada vertice.
    std::vector<vtkIdType>                   arrowOfEdge; ///< Celda de arista -> punto de flecha (-1 si no hay).
    std::optional<Ref>                       current;     ///< Vertice en expansion.
    Real                                   radius = 1;  ///< Radio de los vertices.

    vtkNew<vtkPoints>    points;        ///< Posiciones de los vertices.
    vtkNew<vtkPolyData>  vertexData;    ///< Vertices (puntos con estado).
    vtkNew<vtkIntArray>  vertexState;   ///< GraphVertexState por vertice.
    vtkNew<vtkPolyData>  edgeData;      ///< Aristas (lineas con estado).
    vtkNew<vtkIntArray>  edgeState;     ///< GraphEdgeState por arista.
    vtkNew<vtkPolyData>  arrowData;     ///< Puntas de flecha (solo dirigidos).
    vtkNew<vtkIntArray>  arrowState;    ///< Estado de cada flecha (el de su arista).
    vtkNew<vtkPolyData>  markerData;    ///< Halo del origen y de la meta.

    vtkNew<vtkRenderer>               renderer;    ///< Renderer.
    vtkNew<vtkRenderWindow>           window;      ///< Ventana.
    vtkNew<vtkRenderWindowInteractor> interactor;  ///< Interaccion y timer.
    vtkNew<vtkTextActor>              status;      ///< Texto del paso actual.

    /// Marca los datos como modificados para que se vuelvan a dibujar.
    void modified() {
        vertexState->Modified();
        vertexData->Modified();
        edgeState->Modified();
        edgeData->Modified();
        arrowState->Modified();
        arrowData->Modified();
    }

    /// Estado actual del vertice @p ref.
    GraphVertexState state(Ref ref) const {
        return GraphVertexState(vertexState->GetValue(vertexId.at(ref)));
    }

    /// Cambia el estado del vertice @p ref.
    void setState(Ref ref, GraphVertexState s) { vertexState->SetValue(vertexId.at(ref), VtkInt(s)); }

    /// Cambia el estado de la arista @p id (y de su flecha).
    void setEdge(vtkIdType id, GraphEdgeState s) {
        edgeState->SetValue(id, VtkInt(s));
        if (arrowOfEdge[size_t(id)] >= 0) arrowState->SetValue(arrowOfEdge[size_t(id)], VtkInt(s));
    }

    /// Indice de la arista u -> v (o -1).
    vtkIdType edge(Ref u, Ref v) const {
        auto it = edgeId.find({u, v});
        return it == edgeId.end() ? -1 : it->second;
    }
};

/// Agrega un texto 2D en la posicion de pantalla (x, y).
inline void AddText(vtkRenderer* renderer, const std::string& text, Pixel x, Pixel y, Pixel size,
                    const std::array<Real, 3>& rgb, bool bold = true) {
    vtkNew<vtkTextActor> actor;
    actor->SetInput(text.c_str());
    actor->GetTextProperty()->SetFontSize(size);
    actor->GetTextProperty()->SetColor(rgb[0], rgb[1], rgb[2]);
    actor->GetTextProperty()->SetBold(bold);
    actor->SetDisplayPosition(x, y);
    renderer->AddActor2D(actor);
}

/// Etiquetas de texto (un vtkStringArray) en los puntos de @p data.
inline void AddLabels(vtkRenderer* renderer, vtkPolyData* data, Pixel fontSize, const std::array<Real, 3>& rgb) {
    vtkNew<vtkLabeledDataMapper> mapper;
    mapper->SetInputData(data);
    mapper->SetLabelModeToLabelFieldData();
    mapper->SetFieldDataName("label");
    mapper->GetLabelTextProperty()->SetFontSize(fontSize);
    mapper->GetLabelTextProperty()->SetColor(rgb[0], rgb[1], rgb[2]);
    mapper->GetLabelTextProperty()->BoldOn();
    mapper->GetLabelTextProperty()->ShadowOff();
    mapper->GetLabelTextProperty()->SetJustificationToCentered();
    mapper->GetLabelTextProperty()->SetVerticalJustificationToCentered();
    vtkNew<vtkActor2D> actor;
    actor->SetMapper(mapper);
    renderer->AddActor2D(actor);
}

/**
 * @brief Construye la escena de @p graph.
 *
 * Si todos los vertices tienen posicion se usan sus dos (o tres) primeras
 * coordenadas; si no, se calcula un layout con vtkFast2DLayoutStrategy.
 */
template <typename Graph>
std::unique_ptr<GraphScene> BuildScene(const Graph& graph, const GraphViewOptions& options) {
    auto scene = std::make_unique<GraphScene>();

    struct VertexInfo { Ref ref; std::string label; std::optional<std::array<Real, 3>> pos; };
    struct EdgeInfo   { Ref u, v; Real weight; };
    std::vector<VertexInfo> vertices;
    std::vector<EdgeInfo>   edges;

    graph.forEachVertex([&](const auto& node, const auto& pos) {
        std::ostringstream text;
        text << node.getValue();
        std::optional<std::array<Real, 3>> p;
        if (pos) {
            std::array<Real, 3> xyz{0, 0, 0};
            for (size_t d = 0; d < std::min<size_t>(3, pos->size()); ++d) xyz[d] = (*pos)[d];
            p = xyz;
        }
        vertices.push_back({node.getRef(), text.str(), p});
    });
    graph.forEachEdge([&](Ref u, Ref v, auto w) { edges.push_back({u, v, Real(w)}); });

    for (size_t i = 0; i < vertices.size(); ++i) {
        scene->vertexId[vertices[i].ref] = vtkIdType(i);
        scene->labels[vertices[i].ref]   = vertices[i].label;
    }

    // Posiciones: las del grafo o un layout automatico
    const bool allPositioned = !vertices.empty() &&
        std::all_of(vertices.begin(), vertices.end(), [](const VertexInfo& v) { return v.pos.has_value(); });
    if (allPositioned) {
        for (const auto& v : vertices) scene->points->InsertNextPoint(v.pos->data());
    } else {
        vtkNew<vtkMutableUndirectedGraph> layoutGraph;
        for (size_t i = 0; i < vertices.size(); ++i) layoutGraph->AddVertex();
        for (const auto& e : edges)
            if (e.u != e.v) layoutGraph->AddEdge(scene->vertexId[e.u], scene->vertexId[e.v]);
        vtkNew<vtkFast2DLayoutStrategy> strategy;
        strategy->SetRandomSeed(7);
        vtkNew<vtkGraphLayout> layout;
        layout->SetInputData(layoutGraph);
        layout->SetLayoutStrategy(strategy);
        layout->Update();
        vtkPoints* laidOut = layout->GetOutput()->GetPoints();
        for (vtkIdType i = 0; i < vtkIdType(vertices.size()); ++i) {
            Real p[3];
            laidOut->GetPoint(i, p);
            scene->points->InsertNextPoint(p[0] * 100.0, p[1] * 100.0, 0.0);
        }
    }

    // Radio de los vertices: proporcional al dibujo y menor que la arista mas corta
    Real bounds[6] = {0, 1, 0, 1, 0, 0};
    if (!vertices.empty()) scene->points->GetBounds(bounds);
    const Real diagonal = std::max(1e-9, std::hypot(bounds[1] - bounds[0], bounds[3] - bounds[2], bounds[5] - bounds[4]));
    Real shortest = std::numeric_limits<Real>::infinity();
    for (const auto& e : edges) {
        if (e.u == e.v) continue;
        Real a[3], b[3];
        scene->points->GetPoint(scene->vertexId[e.u], a);
        scene->points->GetPoint(scene->vertexId[e.v], b);
        shortest = std::min(shortest, std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]));
    }
    scene->radius = std::min(0.025 * diagonal, std::isfinite(shortest) ? 0.28 * shortest : 0.025 * diagonal);
    const Real r = scene->radius;

    // Vertices
    vtkNew<vtkCellArray> vertexCells;
    scene->vertexState->SetName("state");
    for (vtkIdType i = 0; i < vtkIdType(vertices.size()); ++i) {
        vertexCells->InsertNextCell(1, &i);
        scene->vertexState->InsertNextValue(VtkInt(GraphVertexState::Unvisited));
    }
    scene->vertexData->SetPoints(scene->points);
    scene->vertexData->SetVerts(vertexCells);
    scene->vertexData->GetPointData()->SetScalars(scene->vertexState);

    // Aristas y, en dirigidos, flechas cerca del destino
    vtkNew<vtkCellArray> lines;
    vtkNew<vtkPoints>    arrowPoints;
    vtkNew<vtkDoubleArray> arrowDirections;
    arrowDirections->SetNumberOfComponents(3);
    arrowDirections->SetName("direction");
    scene->edgeState->SetName("state");
    scene->arrowState->SetName("state");

    vtkNew<vtkPoints>      weightPoints;
    vtkNew<vtkStringArray> weightLabels;
    weightLabels->SetName("label");

    for (const auto& e : edges) {
        const vtkIdType ids[2] = {scene->vertexId[e.u], scene->vertexId[e.v]};
        const vtkIdType cell = lines->InsertNextCell(2, ids);
        scene->edgeState->InsertNextValue(VtkInt(GraphEdgeState::Normal));
        scene->edgeId[{e.u, e.v}] = cell;
        if (!Graph::isDirected()) scene->edgeId[{e.v, e.u}] = cell;

        Real a[3], b[3];
        scene->points->GetPoint(ids[0], a);
        scene->points->GetPoint(ids[1], b);
        const Real dx = b[0] - a[0], dy = b[1] - a[1], dz = b[2] - a[2];
        const Real length = std::hypot(dx, dy, dz);

        vtkIdType arrow = -1;
        if (Graph::isDirected() && length > 0) {
            const Real back = 1.05 * r / length;
            arrow = arrowPoints->InsertNextPoint(b[0] - dx * back, b[1] - dy * back, b[2] - dz * back);
            arrowDirections->InsertNextTuple3(dx / length, dy / length, dz / length);
            scene->arrowState->InsertNextValue(VtkInt(GraphEdgeState::Normal));
        }
        scene->arrowOfEdge.push_back(arrow);

        if (options.showWeights && length > 0) {
            // Al lado de la mitad de la arista, desplazado en la normal
            const Real nx = -dy / length, ny = dx / length;
            weightPoints->InsertNextPoint((a[0] + b[0]) / 2 + nx * 0.9 * r, (a[1] + b[1]) / 2 + ny * 0.9 * r, (a[2] + b[2]) / 2);
            std::ostringstream text;
            text << std::setprecision(3) << e.weight;
            weightLabels->InsertNextValue(text.str());
        }
    }
    scene->edgeData->SetPoints(scene->points);
    scene->edgeData->SetLines(lines);
    scene->edgeData->GetCellData()->SetScalars(scene->edgeState);

    auto vertexColors = MakeLookupTable(VertexColors());
    auto edgeColors   = MakeLookupTable(EdgeColors());

    // Actor de aristas
    vtkNew<vtkPolyDataMapper> edgeMapper;
    edgeMapper->SetInputData(scene->edgeData);
    edgeMapper->SetScalarModeToUseCellData();
    edgeMapper->SetLookupTable(edgeColors);
    edgeMapper->SetScalarRange(0, 2);
    vtkNew<vtkActor> edgeActor;
    edgeActor->SetMapper(edgeMapper);
    edgeActor->GetProperty()->SetLineWidth(3.5f);
    scene->renderer->AddActor(edgeActor);

    // Flechas (conos con la punta en el borde del vertice destino)
    if (arrowPoints->GetNumberOfPoints() > 0) {
        scene->arrowData->SetPoints(arrowPoints);
        scene->arrowData->GetPointData()->SetVectors(arrowDirections);
        scene->arrowData->GetPointData()->SetScalars(scene->arrowState);

        vtkNew<vtkConeSource> cone;
        cone->SetResolution(20);
        cone->SetHeight(1.0);
        cone->SetRadius(0.35);
        cone->SetCenter(-0.5, 0.0, 0.0);
        vtkNew<vtkGlyph3D> arrows;
        arrows->SetInputData(scene->arrowData);
        arrows->SetSourceConnection(cone->GetOutputPort());
        arrows->SetVectorModeToUseVector();
        arrows->OrientOn();
        arrows->SetScaleModeToDataScalingOff();
        arrows->SetScaleFactor(1.4 * r);
        arrows->SetColorModeToColorByScalar();

        vtkNew<vtkPolyDataMapper> arrowMapper;
        arrowMapper->SetInputConnection(arrows->GetOutputPort());
        arrowMapper->SetLookupTable(edgeColors);
        arrowMapper->SetScalarRange(0, 2);
        vtkNew<vtkActor> arrowActor;
        arrowActor->SetMapper(arrowMapper);
        scene->renderer->AddActor(arrowActor);
    }

    // Vertices como esferas coloreadas por estado
    vtkNew<vtkSphereSource> sphere;
    sphere->SetThetaResolution(24);
    sphere->SetPhiResolution(24);
    sphere->SetRadius(1.0);
    vtkNew<vtkGlyph3D> spheres;
    spheres->SetInputData(scene->vertexData);
    spheres->SetSourceConnection(sphere->GetOutputPort());
    spheres->SetScaleModeToDataScalingOff();
    spheres->SetScaleFactor(r);
    spheres->SetColorModeToColorByScalar();
    vtkNew<vtkPolyDataMapper> vertexMapper;
    vertexMapper->SetInputConnection(spheres->GetOutputPort());
    vertexMapper->SetLookupTable(vertexColors);
    vertexMapper->SetScalarRange(0, 4);
    vtkNew<vtkActor> vertexActor;
    vertexActor->SetMapper(vertexMapper);
    vertexActor->GetProperty()->SetAmbient(0.35);
    scene->renderer->AddActor(vertexActor);

    // Halo semitransparente para el origen y la meta (se llena en AnimateSearch)
    vtkNew<vtkSphereSource> halo;
    halo->SetThetaResolution(24);
    halo->SetPhiResolution(24);
    halo->SetRadius(1.0);
    vtkNew<vtkGlyph3D> halos;
    halos->SetInputData(scene->markerData);
    halos->SetSourceConnection(halo->GetOutputPort());
    halos->SetScaleModeToDataScalingOff();
    halos->SetScaleFactor(1.55 * r);
    vtkNew<vtkPolyDataMapper> haloMapper;
    haloMapper->SetInputConnection(halos->GetOutputPort());
    haloMapper->ScalarVisibilityOff();
    vtkNew<vtkActor> haloActor;
    haloActor->SetMapper(haloMapper);
    haloActor->GetProperty()->SetColor(0.1, 0.1, 0.1);
    haloActor->GetProperty()->SetOpacity(0.25);
    scene->renderer->AddActor(haloActor);

    // Etiquetas de vertices (encima de cada uno) y de pesos
    if (options.showLabels) {
        vtkNew<vtkPoints>      labelPoints;
        vtkNew<vtkStringArray> labelTexts;
        labelTexts->SetName("label");
        for (const auto& v : vertices) {
            Real p[3];
            scene->points->GetPoint(scene->vertexId[v.ref], p);
            labelPoints->InsertNextPoint(p[0], p[1] + 1.9 * r, p[2]);
            labelTexts->InsertNextValue(v.label);
        }
        vtkNew<vtkPolyData> labelData;
        labelData->SetPoints(labelPoints);
        labelData->GetPointData()->AddArray(labelTexts);
        AddLabels(scene->renderer, labelData, 15, {0.08, 0.08, 0.08});
    }
    if (options.showWeights && weightPoints->GetNumberOfPoints() > 0) {
        vtkNew<vtkPolyData> weightData;
        weightData->SetPoints(weightPoints);
        weightData->GetPointData()->AddArray(weightLabels);
        AddLabels(scene->renderer, weightData, 12, {0.35, 0.35, 0.35});
    }

    // Titulo, estado y leyenda
    scene->renderer->SetBackground(1.0, 1.0, 1.0);
    vtkviewer_detail::AddTitle(scene->renderer, options.title, options.height);
    scene->status->GetTextProperty()->SetFontSize(17);
    scene->status->GetTextProperty()->SetColor(0.2, 0.2, 0.2);
    scene->status->SetDisplayPosition(16, options.height - 68);
    scene->renderer->AddActor2D(scene->status);

    static constexpr std::array<std::string_view, 5> kNames = {"sin visitar", "frontera", "actual", "cerrado", "camino"};
    for (size_t s = 0; s < kNames.size(); ++s)
        AddText(scene->renderer, "● " + std::string(kNames[s]), 16, 16 + Pixel(kNames.size() - 1 - s) * 22, 15, VertexColors()[s]);

    scene->renderer->ResetCamera();
    scene->renderer->GetActiveCamera()->Zoom(0.92);
    scene->window->AddRenderer(scene->renderer);
    scene->interactor->SetRenderWindow(scene->window);
    vtkNew<vtkInteractorStyleImage> style;  // 2D: arrastrar para mover, rueda para zoom
    scene->interactor->SetInteractorStyle(style);
    return scene;
}

/**
 * @brief Aplica un evento de busqueda a la escena (un paso de la animacion).
 *
 * La misma funcion la usan el timer de la animacion interactiva y el modo sin
 * pantalla, asi que ambos producen exactamente el mismo resultado.
 */
inline void ApplySearchEvent(GraphScene& scene, const SearchEvent& event, size_t step, size_t total) {
    const Ref v = event.vertex;
    auto treeEdgeTo = [&](Ref target, Ref from) {
        auto old = scene.treeEdge.find(target);
        if (old != scene.treeEdge.end() && scene.edgeState->GetValue(old->second) == VtkInt(GraphEdgeState::Tree))
            scene.setEdge(old->second, GraphEdgeState::Normal);
        const vtkIdType id = scene.edge(from, target);
        if (id >= 0) {
            scene.setEdge(id, GraphEdgeState::Tree);
            scene.treeEdge[target] = id;
        }
    };

    switch (event.kind) {
        case SearchEventKind::Discover:
        case SearchEventKind::Relax:
            if (scene.state(v) != GraphVertexState::Path) scene.setState(v, GraphVertexState::Frontier);
            if (event.from) treeEdgeTo(v, *event.from);
            break;
        case SearchEventKind::Visit:
            if (scene.current && scene.state(*scene.current) == GraphVertexState::Current)
                scene.setState(*scene.current, GraphVertexState::Closed);
            scene.setState(v, GraphVertexState::Current);
            scene.current = v;
            break;
        case SearchEventKind::Finish:
            scene.setState(v, GraphVertexState::Closed);
            if (scene.current == v) scene.current.reset();
            break;
        case SearchEventKind::Path:
            scene.setState(v, GraphVertexState::Path);
            if (event.from) {
                const vtkIdType id = scene.edge(*event.from, v);
                if (id >= 0) scene.setEdge(id, GraphEdgeState::Path);
            }
            break;
    }

    std::ostringstream text;
    text << "Paso " << step << "/" << total << ": " << ToString(event.kind) << " " << scene.labels[v];
    if (event.from) text << " (desde " << scene.labels[*event.from] << ")";
    text << ", costo " << std::setprecision(4) << event.cost;
    scene.status->SetInput(text.str().c_str());
    scene.modified();
}

/// Cierra la animacion: el vertice actual pasa a cerrado y se muestra el resumen.
inline void FinishAnimation(GraphScene& scene, size_t total) {
    if (scene.current && scene.state(*scene.current) == GraphVertexState::Current)
        scene.setState(*scene.current, GraphVertexState::Closed);
    scene.current.reset();
    const std::string text = "Fin: " + std::to_string(total) + " pasos";
    scene.status->SetInput(text.c_str());
    scene.modified();
}

/// Estado del timer de la animacion interactiva.
struct AnimationState {
    GraphScene*                     scene  = nullptr;  ///< Escena animada.
    const std::vector<SearchEvent>* events = nullptr;  ///< Eventos a reproducir.
    size_t                          next   = 0;        ///< Siguiente evento.
    VtkInt                          timer  = 0;        ///< Id del timer repetitivo.
    std::string                     pngPath;           ///< PNG del estado final (opcional).
};

/// Callback del timer: aplica un evento por tick y al final guarda el PNG.
inline void OnAnimationTick(vtkObject*, VtkEventId, void* clientData, void*) {
    auto* state = static_cast<AnimationState*>(clientData);
    const size_t total = state->events->size();
    if (state->next < total) {
        ApplySearchEvent(*state->scene, (*state->events)[state->next], state->next + 1, total);
        ++state->next;
    } else {
        FinishAnimation(*state->scene, total);
        state->scene->interactor->DestroyTimer(state->timer);
        state->scene->window->Render();
        if (!state->pngPath.empty()) vtkviewer_detail::SavePNG(state->scene->window, state->pngPath);
        return;
    }
    state->scene->window->Render();
}

} // namespace graphviewer_detail

/**
 * @brief Dibuja el grafo: vertices, aristas (con flechas si es dirigido), valores y pesos.
 * @ingroup visualization
 *
 * Si todos los vertices tienen posicion se respetan; si no, el layout se
 * calcula con vtkFast2DLayoutStrategy.
 */
template <typename Graph>
void ShowGraph(const Graph& graph, const GraphViewOptions& options) {
    auto scene = graphviewer_detail::BuildScene(graph, options);
    scene->status->SetInput((std::to_string(graph.vertexCount()) + " vertices, " +
                             std::to_string(graph.edgeCount()) + " aristas").c_str());
    vtkviewer_detail::Present(scene->window, scene->interactor, options);
}

/**
 * @brief Reproduce los eventos de una busqueda sobre el grafo.
 * @ingroup visualization
 *
 * - Interactivo (`options.interactive`): abre la ventana y aplica un evento
 *   cada `options.msPerStep` milisegundos. Al terminar guarda el PNG si se pidio.
 * - Sin ventana: aplica todos los eventos y guarda el estado final en el PNG.
 *
 * Colores: gris sin visitar, amarillo frontera, rojo actual, azul cerrado y
 * verde camino; las aristas del arbol de busqueda en naranja. El origen y la
 * meta llevan un halo.
 *
 * @param graph   grafo sobre el que se ejecuto la busqueda.
 * @param events  eventos (por ejemplo, de EventRecorder::events()).
 * @param options titulo, PNG, modo interactivo y velocidad.
 */
template <typename Graph>
void AnimateSearch(const Graph& graph, const std::vector<SearchEvent>& events, const GraphViewOptions& options) {
    auto scene = graphviewer_detail::BuildScene(graph, options);

    // Halo en el origen (primer evento) y en la meta (ultimo vertice del camino)
    vtkNew<vtkPoints> markers;
    auto mark = [&](Ref ref) {
        Real p[3];
        scene->points->GetPoint(scene->vertexId.at(ref), p);
        markers->InsertNextPoint(p);
    };
    if (!events.empty()) mark(events.front().vertex);
    if (!events.empty() && events.back().kind == SearchEventKind::Path && events.back().vertex != events.front().vertex)
        mark(events.back().vertex);
    scene->markerData->SetPoints(markers);
    const std::string start = "Paso 0/" + std::to_string(events.size());
    scene->status->SetInput(start.c_str());

    if (!options.interactive) {
        for (size_t i = 0; i < events.size(); ++i)
            graphviewer_detail::ApplySearchEvent(*scene, events[i], i + 1, events.size());
        graphviewer_detail::FinishAnimation(*scene, events.size());
        vtkviewer_detail::Present(scene->window, scene->interactor, options);
        return;
    }

    scene->window->SetSize(options.width, options.height);
    scene->window->SetWindowName(options.title.c_str());
    scene->window->Render();
    scene->interactor->Initialize();

    graphviewer_detail::AnimationState state{scene.get(), &events, 0, 0, options.pngPath};
    vtkNew<vtkCallbackCommand> tick;
    tick->SetCallback(graphviewer_detail::OnAnimationTick);
    tick->SetClientData(&state);
    scene->interactor->AddObserver(vtkCommand::TimerEvent, tick);
    state.timer = scene->interactor->CreateRepeatingTimer(std::max<Millis>(1, options.msPerStep));
    scene->interactor->Start();
}

/**
 * @brief Ejecuta BFS y anima su ejecucion (algoritmo y visualizacion juntos).
 * @ingroup visualization
 * @return el resultado de BreadthFirstSearch().
 */
template <typename Graph>
SearchResult VisualizeBFS(const Graph& graph, Ref source, std::optional<Ref> goal, const GraphViewOptions& options) {
    EventRecorder recorder;
    SearchResult result = BreadthFirstSearch(graph, source, goal, recorder);
    AnimateSearch(graph, recorder.events(), options);
    return result;
}

/**
 * @brief Ejecuta DFS y anima su ejecucion.
 * @ingroup visualization
 * @return el resultado de DepthFirstSearch().
 */
template <typename Graph>
SearchResult VisualizeDFS(const Graph& graph, Ref source, std::optional<Ref> goal, const GraphViewOptions& options) {
    EventRecorder recorder;
    SearchResult result = DepthFirstSearch(graph, source, goal, recorder);
    AnimateSearch(graph, recorder.events(), options);
    return result;
}

/**
 * @brief Ejecuta A* y anima su ejecucion.
 * @ingroup visualization
 * @return el resultado de AStarSearch().
 */
template <typename Graph, typename Heuristic = EuclideanHeuristic>
SearchResult VisualizeAStar(const Graph& graph, Ref source, Ref goal, const GraphViewOptions& options,
                            Heuristic heuristic = Heuristic{}) {
    EventRecorder recorder;
    SearchResult result = AStarSearch(graph, source, goal, heuristic, recorder);
    AnimateSearch(graph, recorder.events(), options);
    return result;
}

#endif // AED_WITH_VTK

#endif // __GRAPHVIEWER_H__
