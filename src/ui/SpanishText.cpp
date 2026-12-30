#include "ui/Language.h"

#include <QHash>

namespace wb {
namespace {

struct Entry {
    const char* source;
    const char* text;
    /// The form for a count other than one, for sources that contain `%n`.
    const char* plural;
};

// The Spanish interface. Entries are keyed by the English string exactly as it
// is written in the code, placeholders and all; a missing entry leaves the
// English in place, so the table can land in pieces without breaking anything.
// Strings that read the same in both languages (the product name, shortcut
// text, pure symbols) are left out on purpose.
const Entry kSpanish[] = {
    // --- Viewport: status, prompts and context menus ------------------------
    {"OpenGL 3.3 core is not available on this system.",
     "OpenGL 3.3 core no está disponible en este sistema.", nullptr},
    {"The viewport shaders failed to compile.",
     "Los shaders de la vista no se pudieron compilar.", nullptr},
    {"Editing component “%1”", "Editando el componente “%1”", nullptr},
    {"Esc returns to the whole model", "Esc vuelve al modelo completo", nullptr},
    {"View mode: middle-drag to orbit  ·  Shift+middle-drag to pan  ·  Wheel to zoom  ·  "
     "pick a tool to edit",
     "Modo vista: botón central para orbitar  ·  Mayús + botón central para desplazar  ·  "
     "Rueda para hacer zoom  ·  elige una herramienta para editar",
     nullptr},
    {"  ·  %1", "  ·  %1", nullptr},
    {" (inferred)", " (inferido)", nullptr},
    {"  ·  %1 axis locked, press the arrow again to release",
     "  ·  eje %1 bloqueado; pulsa la flecha otra vez para soltarlo", nullptr},
    {"  ·  selection is %1 below the ground", "  ·  la selección está %1 por debajo del suelo",
     nullptr},
    {"  ·  lands %1 above the ground", "  ·  aterriza %1 por encima del suelo", nullptr},
    {"  ·  lands %1 below the ground", "  ·  aterriza %1 por debajo del suelo", nullptr},
    {"red (X)", "rojo (X)", nullptr},
    {"green (Y)", "verde (Y)", nullptr},
    {"blue (Z)", "azul (Z)", nullptr},
    {"No drawing tool is active.", "No hay ninguna herramienta de dibujo activa.", nullptr},
    {"Click the point to label first.", "Haz clic primero en el punto que quieres etiquetar.",
     nullptr},
    {"Type a label first.", "Escribe primero una etiqueta.", nullptr},
    {"The tape measure reads clicks; there is nothing to type.",
     "La cinta métrica se usa con clics; no hay nada que escribir.", nullptr},
    {"The protractor reads angles; there is nothing to type.",
     "El transportador lee ángulos; no hay nada que escribir.", nullptr},
    {"Type the bulge distance.", "Escribe la distancia de curvatura.", nullptr},
    {"Click the arc's start and end first.", "Haz clic primero en el inicio y el final del arco.",
     nullptr},
    {"That bulge was not usable.", "Esa curvatura no era válida.", nullptr},
    {"Type an angle in degrees.", "Escribe un ángulo en grados.", nullptr},
    {"Click the pivot point first.", "Haz clic primero en el punto de pivote.", nullptr},
    {"That angle was not usable.", "Ese ángulo no era válido.", nullptr},
    {"Type a factor, or x,y,z for per-axis scaling.",
     "Escribe un factor, o x,y,z para escalar por ejes.", nullptr},
    {"That factor was not usable.", "Ese factor no era válido.", nullptr},
    {"Type a target size like 900 mm, or a factor like 1.5x.",
     "Escribe una medida objetivo como 900 mm, o un factor como 1.5x.", nullptr},
    {"That size was not usable.", "Esa medida no era válida.", nullptr},
    {"Scale refused: select something to scale first.",
     "Escalado rechazado: selecciona primero algo que escalar.", nullptr},
    {"Scale refused: a factor must be finite and not zero.",
     "Escalado rechazado: el factor debe ser finito y distinto de cero.", nullptr},
    {"Scale refused: that scale would not change the size.",
     "Escalado rechazado: ese escalado no cambiaría el tamaño.", nullptr},
    {"Scale refused: that scale would bend a face out of its plane. Scale along the face's own "
     "axes or uniformly.",
     "Escalado rechazado: ese escalado deformaría una cara fuera de su plano. Escala según los "
     "ejes propios de la cara o de forma uniforme.",
     nullptr},
    {"Scale refused: the handle has no length along that axis.",
     "Escalado rechazado: el tirador no tiene longitud en ese eje.", nullptr},
    {"Scale %1: %2 (%3x) — drag, or type a target size like 900 mm or a factor like 1.5x",
     "Escalar %1: %2 (%3x) — arrastra, o escribe una medida objetivo como 900 mm o un factor "
     "como 1.5x",
     nullptr},
    {"Scale: %1x, size %2 — click a point to set the size, or type a factor (x,y,z for per-axis)",
     "Escalar: %1x, tamaño %2 — haz clic en un punto para fijar el tamaño, o escribe un factor "
     "(x,y,z para por ejes)",
     nullptr},
    {"Type a number first.", "Escribe primero un número.", nullptr},
    {"\"%1\" is not a usable length in %2.", "«%1» no es una longitud válida en %2.", nullptr},
    {"The line tool takes a single length.", "La herramienta de línea acepta una sola longitud.",
     nullptr},
    {"Click a start point first.", "Haz clic primero en un punto de inicio.", nullptr},
    {"Type width,depth — for example 20,30 in %1, or one length for a square",
     "Escribe ancho,profundidad — por ejemplo 20,30 en %1, o una sola longitud para un cuadrado",
     nullptr},
    {"Click the first corner first.", "Haz clic primero en la primera esquina.", nullptr},
    {"Type a single radius.", "Escribe un solo radio.", nullptr},
    {"Click the centre first.", "Haz clic primero en el centro.", nullptr},
    {"Move takes a single distance.", "Mover acepta una sola distancia.", nullptr},
    {"Click a base point first.", "Haz clic primero en un punto base.", nullptr},
    {"Offset takes a single distance - negative goes inward.",
     "Desfase acepta una sola distancia: negativa va hacia dentro.", nullptr},
    {"Click a face first.", "Haz clic primero en una cara.", nullptr},
    {"Fillet takes a single radius.", "El redondeo acepta un solo radio.", nullptr},
    {"Click an edge first.", "Haz clic primero en una arista.", nullptr},
    {"This tool takes no typed input.", "Esta herramienta no acepta datos escritos.", nullptr},
    {"Push/Pull takes a single distance — negative pushes in.",
     "Empujar/Tirar acepta una sola distancia: negativa empuja hacia dentro.", nullptr},
    {"Those dimensions were not usable.", "Esas medidas no eran válidas.", nullptr},
    {"Finish Component Edit", "Terminar edición del componente", nullptr},
    {"Edit Label…", "Editar etiqueta…", nullptr},
    {"Edit Label", "Editar etiqueta", nullptr},
    {"Label:", "Etiqueta:", nullptr},
    {"Delete Label", "Eliminar etiqueta", nullptr},
    {"%1 faces selected", "%1 caras seleccionadas", nullptr},
    {"Face selected", "Cara seleccionada", nullptr},
    {"%1 edges selected", "%1 aristas seleccionadas", nullptr},
    {"Edge selected", "Arista seleccionada", nullptr},
    {"%1 points selected", "%1 puntos seleccionados", nullptr},
    {"Point selected", "Punto seleccionado", nullptr},
    {"%1 drawn lines selected", "%1 líneas dibujadas seleccionadas", nullptr},
    {"Drawn line selected", "Línea dibujada seleccionada", nullptr},
    {"%1 vertices selected", "%1 vértices seleccionados", nullptr},
    {"Vertex selected", "Vértice seleccionado", nullptr},
    {"Copy", "Copiar", nullptr},
    {"&Copy", "&Copiar", nullptr},
    {"&Paste", "&Pegar", nullptr},
    {"Paste", "Pegar", nullptr},
    {"Copy the selected faces or placements so they can be pasted.",
     "Copiar las caras o colocaciones seleccionadas para poder pegarlas.", nullptr},
    {"Paste the copied faces or placements as a new, selected copy.",
     "Pegar las caras o colocaciones copiadas como una copia nueva y seleccionada.", nullptr},
    {"Select a face or placement to copy first.",
     "Selecciona una cara o colocación para copiar.", nullptr},
    {"Copied the selection.", "Se copió la selección.", nullptr},
    {"Nothing to paste.", "No hay nada que pegar.", nullptr},
    {"Pasted the copy.", "Se pegó la copia.", nullptr},
    {"Delete", "Eliminar", nullptr},
    {"Move", "Mover", nullptr},
    {"Push/Pull", "Empujar/Tirar", nullptr},
    {"Drill", "Perforar", nullptr},
    {"Fill Opening", "Rellenar abertura", nullptr},
    {"Colour…", "Color…", nullptr},
    {"Face Colour", "Color de cara", nullptr},
    {"Clear Colour", "Quitar color", nullptr},
    {"Wood Finish", "Acabado de madera", nullptr},
    {"Plain Finish", "Acabado liso", nullptr},
    {"Clear Selection", "Quitar selección", nullptr},
    {"Edit Component “%1”", "Editar componente “%1”", nullptr},
    {"Make Unique", "Crear única", nullptr},
    {"Hide", "Ocultar", nullptr},
    {"Unhide All", "Mostrar todo", nullptr},
    {"Showing all hidden placements.", "Mostrando todas las copias ocultas.", nullptr},
    {"Make Group", "Crear grupo", nullptr},
    {"Make Component…", "Crear componente…", nullptr},
    {"Zoom Extents", "Encuadrar todo", nullptr},
    {"Reset View", "Restablecer vista", nullptr},
    {"Groups & Components…", "Grupos y componentes…", nullptr},

    // --- Groups and components panel ---------------------------------------
    {"Groups & Components", "Grupos y componentes", nullptr},
    {"Collections", "Colecciones", nullptr},
    {"Parts", "Piezas", nullptr},
    {"Part", "Pieza", nullptr},
    {"Finished size", "Tamaño acabado", nullptr},
    {"Qty", "Cant.", nullptr},
    {"Bounding box %1", "Caja envolvente %1", nullptr},
    {"Click to select all copies; double-click to rename.",
     "Haz clic para seleccionar todas las copias; haz doble clic para cambiar el nombre.",
     nullptr},
    {"Not a box: the size is its bounding box. Click to select; double-click to rename.",
     "No es una tabla: el tamaño es su caja envolvente. Haz clic para seleccionar; haz doble "
     "clic para cambiar el nombre.",
     nullptr},
    {"%n ungrouped solid(s)", "%n sólido sin agrupar", "%n sólidos sin agrupar"},
    {"Group them", "Agruparlos", nullptr},
    {"Group each ungrouped solid as a part.",
     "Agrupa cada sólido sin agrupar como una pieza.", nullptr},
    {"Rename Part", "Cambiar nombre de la pieza", nullptr},
    {"Minimize groups and components", "Minimizar grupos y componentes", nullptr},
    {"Select", "Seleccionar", nullptr},
    {"Rename…", "Cambiar nombre…", nullptr},
    {"Remove", "Quitar", nullptr},
    {"Rename Component", "Cambiar nombre del componente", nullptr},
    {"Rename Group", "Cambiar nombre del grupo", nullptr},
    {"Rename Placement", "Cambiar nombre de la colocación", nullptr},
    {"Name:", "Nombre:", nullptr},
    {"Group · %1 — %n face(s)", "Grupo · %1 — %n cara", "Grupo · %1 — %n caras"},
    {"Component · %1 — %n face(s)", "Componente · %1 — %n cara", "Componente · %1 — %n caras"},
    {"%n placement(s)", "%n colocación", "%n colocaciones"},
    {"Linked copy %1", "Copia vinculada %1", nullptr},
    {"Click to select, double-click to rename.",
     "Haz clic para seleccionar; haz doble clic para cambiar el nombre.", nullptr},
    {"Click to select this placement; double-click to rename, use × to remove it.",
     "Haz clic para seleccionar esta colocación; haz doble clic para cambiarle el nombre "
     "y usa × para quitarla.",
     nullptr},
    {"Add a linked copy", "Añadir una copia vinculada", nullptr},
    {"Explode placement", "Explotar colocación", nullptr},
    {"Remove %1", "Quitar %1", nullptr},
    {"Linked placement selected", "Colocación vinculada seleccionada", nullptr},
    {"%1 linked placements selected", "%1 colocaciones vinculadas seleccionadas", nullptr},
    {"STL, binary (*.stl);;Wavefront OBJ (*.obj);;SketchUp model (*.skp)",
     "STL, binario (*.stl);;Wavefront OBJ (*.obj);;Modelo de SketchUp (*.skp)", nullptr},
    {"Export &Parts PDF…", "Exportar &PDF de piezas…", nullptr},
    {"Write a parts document PDF with views and an exploded diagram.",
     "Escribe un PDF de piezas con vistas y un diagrama de explosión.", nullptr},
    {"Export Parts PDF", "Exportar PDF de piezas", nullptr},
    {"This model has no grouped parts. Group each part first.",
     "Este modelo no tiene piezas agrupadas. Agrupa primero cada pieza.", nullptr},
    {"Every length in the PDF uses this unit.",
     "Todas las longitudes del PDF usan esta unidad.", nullptr},
    {"Save Parts PDF", "Guardar PDF de piezas", nullptr},
    {"PDF files (*.pdf);;All files (*)",
     "Archivos PDF (*.pdf);;Todos los archivos (*)", nullptr},
    {"Could not export the parts PDF.\n\n%1",
     "No se pudo exportar el PDF de piezas.\n\n%1", nullptr},
    {"Pieces", "Piezas", nullptr},
    {"Unique parts", "Piezas distintas", nullptr},
    {"Pages", "Páginas", nullptr},
    {"The PDF has a general view, an exploded view and one page per part.",
     "El PDF tiene una vista general, una vista explotada y una página por cada pieza distinta.",
     nullptr},
    {"The PDF has a general view and one page per part.",
     "El PDF tiene una vista general y una página por cada pieza distinta.", nullptr},
    {"This is a large document. Export can take a long time.",
     "Este documento es grande. La exportación puede tardar mucho.", nullptr},
    {"Exporting the parts PDF…", "Exportando el PDF de piezas…", nullptr},
    {"Export cancelled", "Exportación cancelada", nullptr},
    {"Rendering the general view…", "Dibujando la vista general…", nullptr},
    {"Rendering the exploded view…", "Dibujando la vista explotada…", nullptr},
    {"Rendering part %1 of %2…", "Dibujando la pieza %1 de %2…", nullptr},
    {"Writing page %1 of %2…", "Escribiendo la página %1 de %2…", nullptr},
    {"File name:", "Nombre del archivo:", nullptr},
    {"Location:", "Ubicación:", nullptr},
    {"Format:", "Formato:", nullptr},
    {"PDF document (*.pdf)", "Documento PDF (*.pdf)", nullptr},
    {"Choose Folder", "Elegir carpeta", nullptr},
    {"Export", "Exportar", nullptr},
    {"Enter a file name.", "Escribe un nombre de archivo.", nullptr},
    {"The file name cannot contain a path.",
     "El nombre del archivo no puede contener una ruta.", nullptr},
    {"Choose a location that exists.", "Elige una ubicación que exista.", nullptr},
    {"%1 already exists. Replace it?", "Ya existe %1. ¿Quieres reemplazarlo?", nullptr},

    // --- The shell: menus, actions and messages ----------------------------
    {"The 3D viewport could not start.\n\n%1\n\nUpdate your graphics driver, or run on a machine "
     "with OpenGL 3.3 support.",
     "La vista 3D no pudo iniciarse.\n\n%1\n\nActualiza el controlador de gráficos o ejecuta "
     "en un equipo con OpenGL 3.3.",
     nullptr},
    {"&New", "&Nuevo", nullptr},
    {"Start an empty document.", "Empezar un documento vacío.", nullptr},
    {"&Open…", "&Abrir…", nullptr},
    {"Open a Workbench 3D document.", "Abrir un documento de Workbench 3D.", nullptr},
    {"Open a Workbench 3D document or a SketchUp model.",
     "Abrir un documento de Workbench 3D o un modelo de SketchUp.", nullptr},
    {"&Save", "&Guardar", nullptr},
    {"Save", "Guardar", nullptr},
    {"Discard", "Descartar", nullptr},
    {"Save the document.", "Guardar el documento.", nullptr},
    {"Save the document under a new name.",
     "Guardar el documento con otro nombre.", nullptr},
    {"Main", "Principal", nullptr},
    {"E&xit", "&Salir", nullptr},
    {"&Perspective", "&Perspectiva", nullptr},
    {"Pa&rallel", "Pa&ralela", nullptr},
    {"Zoom E&xtents", "Encuadrar &todo", nullptr},
    {"&Reset View", "&Restablecer vista", nullptr},
    {"Position Camera", "Posicionar cámara", nullptr},
    {"Click a point to stand the camera there, looking at the orbit centre.",
     "Haz clic en un punto para situar allí la cámara, mirando al centro de órbita.", nullptr},
    {"Look Around", "Mirar alrededor", nullptr},
    {"Orbit", "Órbita", nullptr},
    {"Walk", "Caminar", nullptr},
    {"Walking", "Caminando", nullptr},
    {"Walk through the model; Ctrl runs, Shift moves up and down, Alt ignores collision.",
     "Recorre el modelo caminando; Ctrl corre, Mayús sube y baja, Alt ignora las colisiones.",
     nullptr},
    {"Drag to turn the view from where the camera stands.",
     "Arrastra para girar la vista desde donde está la cámara.", nullptr},
    {"Drag to turn the view around its centre.",
     "Arrastra para girar la vista alrededor de su centro.", nullptr},
    {"&Properties", "Pro&piedades", nullptr},
    {"Show the selected object's properties.",
     "Mostrar las propiedades del objeto seleccionado.", nullptr},
    {"G&roups & Components", "G&rupos y componentes", nullptr},
    {"Show the document's groups and components.",
     "Mostrar los grupos y componentes del documento.", nullptr},
    {"&About Workbench 3D", "&Acerca de Workbench 3D", nullptr},
    {"&File", "&Archivo", nullptr},
    {"Save &As…", "Guardar &como…", nullptr},
    {"&Edit", "&Editar", nullptr},
    {"&Undo", "Des&hacer", nullptr},
    {"&Redo", "&Rehacer", nullptr},
    {"Make &Group", "A&grupar", nullptr},
    {"&Delete", "&Eliminar", nullptr},
    {"Select something to delete first.", "Selecciona antes algo que eliminar.", nullptr},
    {"Deleted the selection.", "Selección eliminada.", nullptr},
    {"&Ungroup", "Desagru&par", nullptr},
    {"Nothing to ungroup.", "No hay nada que desagrupar.", nullptr},
    {"Ungrouped.", "Desagrupado.", nullptr},
    {"&View", "&Ver", nullptr},
    {"Section &Plane", "&Plano de sección", nullptr},
    {"&Off", "&Desactivado", nullptr},
    {"From &X", "Desde &X", nullptr},
    {"From &Y", "Desde &Y", nullptr},
    {"From &Z", "Desde &Z", nullptr},
    {"Section:", "Sección:", nullptr},
    {"Move the section plane through the model.",
     "Mover el plano de sección a través del modelo.", nullptr},
    {"&Settings", "A&justes", nullptr},
    {"&X-Ray", "&Rayos X", nullptr},
    {"Draw faces as glass so every edge and corner of the model is visible.",
     "Dibujar las caras como cristal para que se vean todas las aristas y esquinas del modelo.",
     nullptr},
    {"X-ray on", "Rayos X activados", nullptr},
    {"X-ray off", "Rayos X desactivados", nullptr},
    {"&Reference Lines", "Líneas de &referencia", nullptr},
    {"Show dotted alignment lines while the line tool draws a segment.",
     "Mostrar líneas de alineación punteadas mientras la herramienta de línea dibuja un "
     "segmento.",
     nullptr},
    {"Reference lines on", "Líneas de referencia activadas", nullptr},
    {"Reference lines off", "Líneas de referencia desactivadas", nullptr},
    {"Cursor &Dot", "Punto del &cursor", nullptr},
    {"Sketchy &Edges", "&Aristas a lápiz", nullptr},
    {"Draw edges as slightly hand-wobbled strokes instead of straight lines.",
     "Dibuja las aristas como trazos ligeramente temblorosos en vez de líneas rectas.", nullptr},
    {"Sketchy edges on", "Aristas a lápiz activadas", nullptr},
    {"Sketchy edges off", "Aristas a lápiz desactivadas", nullptr},
    {"Sun and &Shadows", "Sol y &sombras", nullptr},
    {"Cast shadows from a directional sun across the model.",
     "Proyecta sombras de un sol direccional sobre el modelo.", nullptr},
    {"Sun and shadows on", "Sol y sombras activados", nullptr},
    {"Sun and shadows off", "Sol y sombras desactivados", nullptr},
    {"Hide &Rest of Model", "Ocultar el &resto del modelo", nullptr},
    {"While editing a component, show only its own geometry.",
     "Al editar un componente, mostrar solo su propia geometría.", nullptr},
    {"Hide rest of model on", "Resto del modelo oculto", nullptr},
    {"Hide rest of model off", "Resto del modelo visible", nullptr},
    {"Put a small dot at the drawing cursor's hotspot for precise aiming.",
     "Poner un punto pequeño en el punto activo del cursor de dibujo para apuntar con precisión.",
     nullptr},
    {"Cursor dot on", "Punto del cursor activado", nullptr},
    {"Cursor dot off", "Punto del cursor desactivado", nullptr},
    {"&Preferences...", "&Preferencias...", nullptr},
    {"Camera speed and display options, saved for the next session.",
     "Velocidad de cámara y opciones de visualización, guardadas para la próxima sesión.",
     nullptr},
    {"&Help", "A&yuda", nullptr},
    {"Tool &Guide…", "&Guía de herramientas…", nullptr},
    {"Tool Guide", "Guía de herramientas", nullptr},
    {"Pick a tool or window to see its gesture and settings. Shortcuts follow Settings → "
     "Preferences → Key bindings.",
     "Elige una herramienta o una ventana para ver su gesto y sus ajustes. Los atajos vienen "
     "de Ajustes → Preferencias → Atajos.", nullptr},
    {"Search the guide…", "Buscar en la guía…", nullptr},
    {"Search the guide", "Buscar en la guía", nullptr},
    {"Nothing matches your search.", "Nada coincide con tu búsqueda.", nullptr},
    {"Tools", "Herramientas", nullptr},
    {"Joints", "Ensambles", nullptr},
    {"Router bit", "Fresa", nullptr},
    {"Board stock", "Tablas", nullptr},
    {"Round nose", "Nariz redonda", nullptr},
    {"120 V-groove", "Ranura en V de 120", nullptr},
    {"Cove", "Gola", nullptr},
    {"Straight", "Recta", nullptr},
    {"Roman ogee", "Gola romana", nullptr},
    {"Double Roman", "Romano doble", nullptr},
    {"Mortising", "Mortaja", nullptr},
    {"Mortise", "Mortaja", nullptr},
    {"Tenon", "Espiga", nullptr},
    {"Diameter", "Diámetro", nullptr},
    {"Hover a straight convex edge to see the router base and its bit, then click to cut. Tab "
     "swaps the reference face, [ and ] change bit; type a depth in the measurements box.",
     "Pasa sobre una arista convexa recta para ver la base de la fresadora y su fresa, luego "
     "haz clic para cortar. Tab cambia la cara de referencia, [ y ] cambian la fresa; escribe "
     "una profundidad en la caja de medidas.",
     nullptr},
    {"Materials and Paint", "Materiales y pintura", nullptr},
    {"Groups and Components", "Grupos y componentes", nullptr},
    {"Rabbet joint", "Ensambles: rebaje", nullptr},
    {"Groove joint", "Ensambles: ranura", nullptr},
    {"Dado joint", "Ensambles: mortaja pasante", nullptr},
    {"Half lap", "Media madera", nullptr},
    {"Dovetails, repeated", "Cola de milano repetida", nullptr},
    {"Router: round-over", "Fresa: redondeo", nullptr},
    {"Router: chamfer", "Fresa: chaflán", nullptr},
    {"Router: rabbeting", "Fresa: rebaje", nullptr},
    {"J opens the Joints card beside the canvas. It lists the seven single presets and the "
     "Dovetails and Box joint families with the socket count, widths, depth, flare angle and Fit "
     "evenly. Cut matching (or M) unlocks after a primary cut and arms the pins on the mating "
     "board, and [ or ] cycle the presets. Shift+wheel sets the width or the count and Ctrl+wheel "
     "the depth without leaving the canvas. Choosing the Joint tool brings the card back if it "
     "was closed.",
     "J abre la tarjeta de ensambles junto al lienzo. Lista los siete preajustes simples y las "
     "familias de cola de milano y caja con el número de muescas, anchos, profundidad, ángulo y "
     "Ajustar uniformemente. Cortar correspondientes (o M) se desbloquea tras un corte primario "
     "y arma las espigas en la tabla pareja, y [ o ] cambian el preajuste. Shift+rueda ajusta el "
     "ancho o el número y "
     "Ctrl+rueda la profundidad sin salir del lienzo. Elegir la herramienta Ensamble trae la "
     "tarjeta de vuelta si estaba cerrada.", nullptr},
    {"U opens the Router bit card. Choose Round-over, Chamfer or Rabbeting, set the size, depth "
     "and angle, and turn the Bearing face cue on or off; [ or ] cycle the bits. Hover a convex "
     "edge for the sweep preview, Tab swaps the reference face, and a click cuts the profile as "
     "ordinary face geometry. A bit or depth that does not fit the two faces is refused, and the "
     "status line says why.",
     "U abre la tarjeta de fresa. Elige Redondeo, Chaflán o Rebaje, ajusta el tamaño, la "
     "profundidad y el ángulo, y activa o desactiva la guía de cara de apoyo; [ o ] cambian la "
     "fresa. Pasa sobre una arista convexa para ver el barrido, Tab cambia la cara de "
     "referencia, y un clic corta el perfil como geometría normal. Una fresa o profundidad que "
     "no cabe en las dos caras se rechaza y la barra de estado explica por qué.", nullptr},
    {"K opens the Board stock card with the nine dressed stock sizes and a length field. Clicking "
     "a size or editing the length moves the preview, and [ or ] cycle the presets. Each placed "
     "board is a closed grouped solid, so it moves, rotates, scales and snaps as one piece. The "
     "tool stays armed with the last size for laying out several pieces in a row.",
     "K abre la tarjeta de tablas con las nueve medidas cepilladas y un campo de longitud. "
     "Elegir una medida o editar la longitud mueve la vista previa, y [ o ] cambian el "
     "preajuste. Cada tabla colocada es un sólido cerrado agrupado, así que se mueve, gira, "
     "escala y ajusta como una pieza. La herramienta sigue armada con la última medida para "
     "colocar varias seguidas.", nullptr},
    {"The Materials panel (the right rail's third icon, or View > Materials) holds Colors, Wood, "
     "Surfaces and Patterns. Clicking a swatch fills the selection and arms Paint (B), so the next "
     "face clicked takes the same material. Grain sets the direction for an object or for a single "
     "face, and Plain clears both colour and texture.",
     "El panel de materiales (el tercer icono de la barra derecha, o Ver > Materiales) contiene "
     "Colores, Madera, Superficies y Patrones. Un clic en una muestra rellena la selección y "
     "arma Pintura (B), así que la siguiente cara recibe el mismo material. Veta fija la "
     "dirección para un objeto o para una cara, y Liso quita el color y la textura.", nullptr},
    {"The Groups & Components panel lists every group and component with its face count and lets "
     "you select, rename or remove it. Linked copies share a definition, have their own rows, and "
     "can be made unique or exploded; Make Group is Ctrl+G and Ungroup is Ctrl+Shift+G. The "
     "Properties panel beside it measures whatever is selected.",
     "El panel de grupos y componentes lista cada grupo y componente con su número de caras y "
     "permite seleccionarlo, renombrarlo o quitarlo. Las copias vinculadas comparten definición, "
     "tienen su propia fila y se pueden hacer únicas o explotar; Crear grupo es Ctrl+G y "
     "Desagrupar Ctrl+Shift+G. El panel de propiedades de al lado mide lo que esté seleccionado.",
     nullptr},
    {"%1 demonstration", "Demostración de %1", nullptr},
    {"Show a card for each tool with an animated example and how to use it.",
     "Mostrar una tarjeta por herramienta con un ejemplo animado y cómo usarla.", nullptr},
    {"View is the camera-only mode the window opens in. Clicks and hovering leave geometry "
     "untouched, while orbit, pan and zoom keep working. Press V or choose another tool to start "
     "editing.",
     "Vista es el modo solo de cámara con el que se abre la ventana. Los clics y el puntero no "
     "tocan la geometría, mientras orbitar, desplazar y hacer zoom siguen funcionando. Pulsa V o "
     "elige otra herramienta para empezar a editar.", nullptr},
    {"Click a face, edge, vertex, point, guide or label to select it. Shift-click adds or removes "
     "items, dragging selects a box of faces, and M moves the selection.",
     "Haz clic en una cara, arista, vértice, punto, guía o etiqueta para seleccionarla. "
     "Mayús+clic añade o quita elementos, arrastrar selecciona un recuadro de caras y M mueve la "
     "selección.", nullptr},
    {"Click a face, edge, label or guide to remove it, or drag across geometry to mark everything "
     "the stroke crosses and delete it in one undo step. Erasing a shared edge heals coplanar "
     "faces.",
     "Haz clic en una cara, arista, etiqueta o guía para quitarla, o arrastra sobre la geometría "
     "para marcar todo lo que cruce el trazo y eliminarlo en un solo paso de deshacer. Borrar una "
     "arista compartida une las caras coplanares.", nullptr},
    {"Click the start point, then the end point. Keep clicking to chain segments; closing a loop "
     "makes a face. Type a length while drawing for an exact segment.",
     "Haz clic en el punto de inicio y luego en el punto final. Sigue haciendo clic para encadenar "
     "segmentos; cerrar un bucle crea una cara. Escribe una longitud mientras dibujas para un "
     "segmento exacto.", nullptr},
    {"Click one corner, then the opposite corner. Point at a face, wall or opening to draw in its "
     "plane. Type width,depth, or width,depth,height to make a box.",
     "Haz clic en una esquina y luego en la opuesta. Apunta a una cara, pared o hueco para dibujar "
     "en su plano. Escribe ancho,profundidad, o ancho,profundidad,altura para crear una caja.",
     nullptr},
    {"Click the centre, then a point on the rim. Type a side count first, such as 12s, to change "
     "the segments; type a radius for an exact size.",
     "Haz clic en el centro y luego en un punto del borde. Escribe primero un número de lados, como "
     "12s, para cambiar los segmentos; escribe un radio para un tamaño exacto.", nullptr},
    {"Click the start, click the end, then move the bulge and click. Type a bulge distance for "
     "exact curvature.",
     "Haz clic en el inicio, haz clic en el final y luego mueve la curvatura y haz clic. Escribe "
     "una distancia de curvatura para una curvatura exacta.", nullptr},
    {"Click the centre, then a point on the rim to draw a six-sided polygon. Like Circle, it "
     "accepts a side count and a typed radius.",
     "Haz clic en el centro y luego en un punto del borde para dibujar un polígono de seis lados. "
     "Como en Círculo, acepta un número de lados y un radio escrito.", nullptr},
    {"Click a face and drag to extrude or recess it. Type a distance for an exact move, or hold "
     "Ctrl to stand a new separate volume on the face. Parallel faces snap into alignment.",
     "Haz clic en una cara y arrastra para extruirla o hundirla. Escribe una distancia para un "
     "movimiento exacto o mantén Ctrl para levantar un volumen nuevo sobre la cara. Las caras "
     "paralelas se alinean solas.", nullptr},
    {"Click a face, edge, vertex, point or drawn line, then pick a base point and a destination. "
     "Type a distance, or hold Alt to copy instead of move.",
     "Haz clic en una cara, arista, vértice, punto o línea dibujada, luego elige un punto base y un "
     "destino. Escribe una distancia o mantén Alt para copiar en vez de mover.", nullptr},
    {"Click the pivot, then a reference point, and drag to turn the selection. Type an angle in "
     "degrees for an exact turn around the vertical axis.",
     "Haz clic en el pivote, luego en un punto de referencia y arrastra para girar la selección. "
     "Escribe un ángulo en grados para un giro exacto alrededor del eje vertical.", nullptr},
    {"Click the pivot, then a reference point, and drag to scale the selection. Type a factor, or "
     "x,y,z for per-axis scaling.",
     "Haz clic en el pivote, luego en un punto de referencia y arrastra para escalar la selección. "
     "Escribe un factor, o x,y,z para escalar por ejes.", nullptr},
    {"Click two points to measure between them. The reading stays as a guide line; hold Ctrl on "
     "the second click to keep it as a dimension that follows the project unit.",
     "Haz clic en dos puntos para medir entre ellos. La lectura queda como línea de guía; mantén "
     "Ctrl en el segundo clic para conservarla como cota que sigue la unidad del proyecto.",
     nullptr},
    {"Click the corner, then a point along the first edge. Move to preview the angle, then click a "
     "point along the second edge to leave the reading and a guide line.",
     "Haz clic en la esquina y luego en un punto de la primera arista. Mueve para previsualizar el "
     "ángulo y haz clic en un punto de la segunda arista para dejar la lectura y una línea de "
     "guía.", nullptr},
    {"Hover a face to preview a joint cut at the nearest edge. Click to cut, [ or ] cycles presets, "
     "and the Joints card sets width and depth; Shift+wheel changes width and Ctrl+wheel depth, "
     "and on a touchpad Alt + swipe changes width and Alt + Ctrl + swipe depth.",
     "Pasa el puntero por una cara para previsualizar un corte de unión en la arista más cercana. "
     "Haz clic para cortar, [ o ] cambian el preajuste y la tarjeta Uniones fija ancho y "
     "profundidad; Mayús+rueda cambia el ancho y Ctrl+rueda la profundidad, y en un panel táctil, "
     "Alt + gesto cambia el ancho y Alt + Ctrl + gesto la profundidad.", nullptr},
    {"Click a face, then click again or type a distance. Positive grows the boundary, negative "
     "shrinks it, and every opening on the face offsets with it.",
     "Haz clic en una cara y luego otra vez o escribe una distancia. Positiva agranda el borde, "
     "negativa lo encoge, y todos los huecos de la cara se desplazan con él.", nullptr},
    {"Click an edge to round it between its two faces. Type a radius to adjust the preview, then "
     "click to commit; the rounded edge can be selected again later.",
     "Haz clic en una arista para redondearla entre sus dos caras. Escribe un radio para ajustar la "
     "vista previa y haz clic para aplicarlo; la arista redondeada se puede volver a seleccionar "
     "después.", nullptr},
    {"Click the point to label, then click where the label should sit; a leader line joins them. "
     "Type the text and press Enter. Double-click a label to edit it.",
     "Haz clic en el punto a etiquetar y luego donde debe ir la etiqueta; una línea guía los une. "
     "Escribe el texto y pulsa Intro. Haz doble clic en una etiqueta para editarla.", nullptr},
    {"Pick a colour or finish in the Materials panel, then choose Paint and click faces to fill "
     "them. The panel's swatch is the material Paint applies.",
     "Elige un color o acabado en el panel Materiales, luego Pintar y haz clic en las caras para "
     "rellenarlas. La muestra del panel es el material que aplica Pintar.", nullptr},
    {"Click a point to stand the camera there while the orbit centre stays put. Escape cancels the "
     "click; the mode ends after one placement.",
     "Haz clic en un punto para situar allí la cámara manteniendo el centro de órbita. Escape "
     "cancela el clic; el modo termina tras una colocación.", nullptr},
    {"Drag to turn the view from where the camera already stands. The eye stays fixed and the mode "
     "stays armed between drags until Escape or another tool.",
     "Arrastra para girar la vista desde donde está la cámara. El ojo queda fijo y el modo sigue "
     "armado entre arrastres hasta Escape u otra herramienta.", nullptr},
    {"Drag to turn the view around its centre. The mode stays armed between drags until Escape or "
     "another tool, and works like middle-drag.",
     "Arrastra para girar la vista alrededor de su centro. El modo sigue armado entre arrastres "
     "hasta Escape u otra herramienta, y funciona como arrastrar con el botón central.", nullptr},
    {"Drag to walk through the model at the height above the floor under you. Ctrl runs, Shift "
     "changes height and Alt ignores collision; Escape ends the mode.",
     "Arrastra para caminar por el modelo a la altura del suelo que tengas debajo. Ctrl corre, "
     "Mayús cambia la altura y Alt ignora las colisiones; Escape termina el modo.", nullptr},
    {"Preferences saved.", "Preferencias guardadas.", nullptr},
    {"%1 — planned for %2", "%1 — previsto para %2", nullptr},
    {"%1 FPS", "%1 FPS", nullptr},
    {"— FPS", "— FPS", nullptr},
    {"Frames drawn per second.", "Fotogramas dibujados por segundo.", nullptr},
    {"Units:", "Unidades:", nullptr},
    {"Millimeters", "Milímetros", nullptr},
    {"Centimeters", "Centímetros", nullptr},
    {"Meters", "Metros", nullptr},
    {"Inches", "Pulgadas", nullptr},
    {"Unit for typed lengths and readouts. Geometry is unchanged.",
     "Unidad para las longitudes escritas y las lecturas. La geometría no cambia.", nullptr},
    {"Measurements:", "Medidas:", nullptr},
    {"type 20,20", "escribe 20,20", nullptr},
    {"Exact dimensions in millimeters, for example 20,20. You can type while drawing — no need "
     "to click here.",
     "Medidas exactas en milímetros, por ejemplo 20,20. Puedes escribir mientras dibujas: no "
     "hace falta hacer clic aquí.",
     nullptr},
    {"Properties", "Propiedades", nullptr},
    {"Select faces to group first.", "Selecciona antes caras para agrupar.", nullptr},
    {"Could not group that selection.", "No se pudo agrupar esa selección.", nullptr},
    {"Grouped %n face(s).", "Se agrupó %n cara.", "Se agruparon %n caras."},
    {"Select faces to make a component first.",
     "Selecciona antes caras para crear un componente.", nullptr},
    {"Make Component", "Crear componente", nullptr},
    {"Component", "Componente", nullptr},
    {"Could not make a component from that selection.",
     "No se pudo crear un componente con esa selección.", nullptr},
    {"Component created.", "Componente creado.", nullptr},
    {"Could not open that document.\n\n%1", "No se pudo abrir ese documento.\n\n%1", nullptr},
    {"Could not create that project.\n\n%1", "No se pudo crear ese proyecto.\n\n%1", nullptr},
    {"Open Workbench 3D Document", "Abrir documento de Workbench 3D", nullptr},
    {"Open Workbench 3D or SketchUp Document",
     "Abrir documento de Workbench 3D o SketchUp", nullptr},
    {"Workbench 3D documents (*.wb);;All files (*)",
     "Documentos de Workbench 3D (*.wb);;Todos los archivos (*)", nullptr},
    {"Workbench 3D documents (*.wb);;SketchUp models (*.skp);;All files (*)",
     "Documentos de Workbench 3D (*.wb);;Modelos de SketchUp (*.skp);;Todos los archivos (*)",
     nullptr},
    {"Workbench & SketchUp (*.wb *.skp);;Workbench 3D documents (*.wb);;SketchUp models (*.skp);;All files (*)",
     "Workbench y SketchUp (*.wb *.skp);;Documentos de Workbench 3D (*.wb);;Modelos de SketchUp (*.skp);;Todos los archivos (*)",
     nullptr},
    {"Could not save the document.\n\n%1", "No se pudo guardar el documento.\n\n%1", nullptr},
    {"Saved %1", "Guardado %1", nullptr},
    {"Auto-saved %1", "Guardado automático de %1", nullptr},
    {"Auto-saved a recovery copy of %1", "Se guardó una copia de recuperación de %1", nullptr},
    {"Restore", "Restaurar", nullptr},
    {"Restored unsaved changes for %1", "Se restauraron los cambios sin guardar de %1", nullptr},
    {"Workbench 3D found unsaved work for %1 from a previous session. Restore it?",
     "Workbench 3D encontró trabajo sin guardar de %1 en una sesión anterior. ¿Restaurarlo?",
     nullptr},
    {"Show auto-save notification", "Mostrar notificación de guardado automático", nullptr},
    {"Show a green message after the document is saved automatically.",
     "Mostrar un mensaje verde después de guardar el documento automáticamente.", nullptr},
    {"Save Workbench 3D Document", "Guardar documento de Workbench 3D", nullptr},
    {"untitled.wb", "sin-titulo.wb", nullptr},
    {"This model has unsaved changes.", "Este modelo tiene cambios sin guardar.", nullptr},
    {"Untitled", "Sin título", nullptr},
    {"Exact dimensions in %1. Enter applies them to the active tool.",
     "Medidas exactas en %1. Intro las aplica a la herramienta activa.", nullptr},
    {"Editing %1", "Editando %1", nullptr},
    {"Parallel", "Paralela", nullptr},
    {"Perspective", "Perspectiva", nullptr},
    {"%1  ·  distance %2  ·  %n face(s)", "%1  ·  distancia %2  ·  %n cara",
     "%1  ·  distancia %2  ·  %n caras"},
    {"About Workbench 3D", "Acerca de Workbench 3D", nullptr},
    {"Workbench 3D %1", "Workbench 3D %1", nullptr},
    {"A focused 3D sketching tool: draw a shape, push and pull it into a solid, and measure it. "
     "Line and Rectangle draw with live inference.",
     "Una herramienta de bocetos 3D centrada en lo esencial: dibuja una forma, empújala y tírala "
     "hasta convertirla en un sólido, y mídela. Línea y Rectángulo dibujan con inferencia en vivo.",
     nullptr},
    {"Workbench 3D on GitHub", "Workbench 3D en GitHub", nullptr},

    // --- Preferences -------------------------------------------------------
    {"Preferences", "Preferencias", nullptr},
    {"Speed", "Velocidad", nullptr},
    {"Pointer", "Puntero", nullptr},
    {"Device:", "Dispositivo:", nullptr},
    {"Mouse (wheel)", "Ratón (rueda)", nullptr},
    {"Touchpad", "Panel táctil", nullptr},
    {"Two-finger swipe mapped to:", "Gesto de dos dedos asignado a:", nullptr},
    {"Orbit", "Órbita", nullptr},
    {"Pan", "Desplazar", nullptr},
    {"Zoom", "Zoom", nullptr},
    {"Shift + swipe and Ctrl + swipe take the other two motions, so all three stay one "
     "gesture away.",
     "Mayús + gesto y Ctrl + gesto hacen las otras dos acciones, así que las tres quedan a un "
     "gesto de distancia.",
     nullptr},
    {"A touchpad sends smooth scrolling instead of wheel notches, so it is read as a gesture. "
     "The wheel of a mouse always zooms, even when it reports fine deltas or only pixels.",
     "Un panel táctil envía desplazamiento continuo en lugar de muescas de rueda, así que se "
     "lee como un gesto. La rueda de un ratón siempre hace zoom, aunque informe deltas finos "
     "o solo píxeles.",
     nullptr},
    {" deg/px", " °/px", nullptr},
    {"How far the view turns for each pixel the middle mouse button is dragged.\nLower is calmer.",
     "Cuánto gira la vista por cada píxel que se arrastra con el botón central.\nMás bajo, más "
     "tranquilo.",
     nullptr},
    {"Orbit (middle-drag)", "Órbita (arrastrar con el botón central)", nullptr},
    {"Direction", "Dirección", nullptr},
    {"Invert orbit (middle-drag)", "Invertir órbita (botón central)", nullptr},
    {"Invert pan (Shift + middle-drag)", "Invertir desplazamiento (Mayús + botón central)",
     nullptr},
    {"Invert zoom (wheel)", "Invertir zoom (rueda)", nullptr},
    {"How far the view slides for each pixel of a Shift + middle-drag, relative to\nthe drag "
     "distance.",
     "Cuánto se desplaza la vista por cada píxel de Mayús + botón central, respecto a la\n"
     "distancia arrastrada.",
     nullptr},
    {"Pan (Shift + middle-drag)", "Desplazar (Mayús + botón central)", nullptr},
    {"How far one wheel notch zooms. Shift + wheel is a quarter notch\nand follows this setting "
     "too.",
     "Cuánto acerca un paso de rueda. Mayús + rueda es un cuarto de paso y también\nsigue este "
     "ajuste.",
     nullptr},
    {"Zoom (wheel)", "Zoom (rueda)", nullptr},
    {"Middle-drag orbits, Shift + middle-drag pans and the wheel zooms. These speeds scale each "
     "gesture; they do not change which gesture does what.",
     "Arrastrar con el botón central orbita, con Mayús desplaza y la rueda hace zoom. Estas "
     "velocidades escalan cada gesto; no cambian qué hace cada gesto.",
     nullptr},
    {"Scene", "Escena", nullptr},
    {"Scenes", "Escenas", nullptr},
    {"&Scenes", "&Escenas", nullptr},
    {"Minimize scenes", "Minimizar escenas", nullptr},
    {"Add scene", "Añadir escena", nullptr},
    {"Save the current camera view as a scene.",
     "Guarda la vista actual de la cámara como escena.", nullptr},
    {"Rename Scene", "Renombrar escena", nullptr},
    {"Click to restore this view; double-click to rename, use × to remove.",
     "Haz clic para restaurar esta vista; doble clic para renombrarla, usa × para quitarla.",
     nullptr},
    {"Show the document's saved camera views.",
     "Muestra las vistas de cámara guardadas del documento.", nullptr},
    {"Scene added.", "Escena añadida.", nullptr},
    {"Restored scene “%1”.", "Escena “%1” restaurada.", nullptr},
    {"X-ray: draw faces as glass (Ctrl+Shift+X)",
     "Rayos X: dibujar las caras como cristal (Ctrl+Shift+X)", nullptr},
    {"Reference lines while drawing", "Líneas de referencia al dibujar", nullptr},
    {"Snap boards to other boards while moving",
     "Ajustar tableros a otros tableros al moverlos", nullptr},
    {"Moving a board near another board snaps it to the matching face, end "
     "or side.\nTurn this off to move boards freely without board snaps.",
     "Mover un tablero cerca de otro lo ajusta a la cara, extremo o lado "
     "correspondiente.\nDesactívalo para mover tableros libremente sin ajustes.",
     nullptr},
    {"Cursor dot at the drawing hotspot", "Punto del cursor en el punto activo", nullptr},
    {"Face highlight:", "Resalte de caras:", nullptr},
    {"Cyan selection, teal hover", "Cian al seleccionar, verde azulado al pasar", nullptr},
    {"Teal selection, cyan hover", "Verde azulado al seleccionar, cian al pasar", nullptr},
    {"Interface", "Interfaz", nullptr},
    {"Interface theme:", "Tema de la interfaz:", nullptr},
    {"Light", "Claro", nullptr},
    {"Dark", "Oscuro", nullptr},
    {"Follow the system", "Seguir el sistema", nullptr},
    {"Palette:", "Paleta:", nullptr},
    {"Classic", "Clásico", nullptr},
    {"Studio", "Estudio", nullptr},
    {"Forest", "Bosque", nullptr},
    {"Plum", "Ciruela", nullptr},
    {"Amber", "Ámbar", nullptr},
    {"Rose", "Rosa", nullptr},
    {"Draws the menus, bars, panels and dialogs in this theme, as soon as\n"
     "it is chosen. Follow the system uses the operating system's light\n"
     "or dark setting. The editor keeps its own colours.",
     "Dibuja los menús, las barras, los paneles y los diálogos con este tema, en cuanto\n"
     "se elige. Seguir el sistema usa el ajuste claro u oscuro del sistema operativo.\n"
     "El editor conserva sus propios colores.",
     nullptr},
    {"Chooses the colour palette for the interface, as soon as\n"
     "it is chosen. The editor keeps its own colours.",
     "Elige la paleta de colores de la interfaz, en cuanto\nse elige. El editor conserva sus "
     "propios colores.",
     nullptr},
    {"Bar translucency:", "Transparencia de las barras:", nullptr},
    {"How much of what is behind the command bar and the tool palette shows through.\n"
     "0 draws them solid; higher lets more of the grid show through the palette.",
     "Cuánto de lo que hay detrás de la barra de comandos y de la paleta de herramientas se "
     "deja ver.\n0 las dibuja opacas; más alto deja ver más la cuadrícula a través de la "
     "paleta.",
     nullptr},
    {"Which palette colour fills a selected face. The muted teal is the strongest contrast\n"
     "against the model, but the edges drawn over a selected face read less clearly under it.",
     "Qué color de la paleta rellena una cara seleccionada. El verde azulado apagado es el mayor\n"
     "contraste contra el modelo, pero las aristas sobre una cara seleccionada se leen peor.",
     nullptr},
    {"These are saved with the camera speeds and key bindings when you press OK.",
     "Se guardan con las velocidades de cámara y los atajos al pulsar Aceptar.", nullptr},
    {"Tool", "Herramienta", nullptr},
    {"Key", "Tecla", nullptr},
    {"Tool keys work in the viewport. Clear a key to leave that tool to the palette alone; two "
     "tools on the same key will make one of them unreachable.",
     "Las teclas de herramienta funcionan en la vista. Borra una tecla para dejar esa "
     "herramienta solo en la paleta; dos herramientas con la misma tecla harán que una no sea "
     "alcanzable.",
     nullptr},
    {"Camera", "Cámara", nullptr},
    {"Display", "Visualización", nullptr},
    {"Key bindings", "Atajos", nullptr},
    {"Restore Defaults", "Restaurar valores", nullptr},
    {"Language", "Idioma", nullptr},
    {"Saving", "Guardado", nullptr},
    {"Auto-save the document", "Guardado automático del documento", nullptr},
    {"Writes a recovery copy of a modified document while you work.\n"
     "The saved document file is only replaced by Save.",
     "Escribe una copia de recuperación de un documento con cambios mientras trabajas.\n"
     "El archivo guardado solo se reemplaza al guardar.",
     nullptr},
    {"Every:", "Cada:", nullptr},
    {"How often the recovery copy is written.",
     "Cada cuánto se escribe la copia de recuperación.", nullptr},
    {"Interface language:", "Idioma de la interfaz:", nullptr},
    {"The interface language changes the next time Workbench 3D starts.",
     "El idioma de la interfaz cambia la próxima vez que se inicie Workbench 3D.", nullptr},

    // --- Properties panel ---------------------------------------------------
    {"Group “%1”", "Grupo “%1”", nullptr},
    {"Component “%1”", "Componente “%1”", nullptr},
    {"Minimize properties", "Minimizar propiedades", nullptr},
    {"SELECTION", "SELECCIÓN", nullptr},
    {"Nothing selected", "Nada seleccionado", nullptr},
    {"MODEL", "MODELO", nullptr},
    {"Faces", "Caras", nullptr},
    {"Edges", "Aristas", nullptr},
    {"Vertices", "Vértices", nullptr},
    {"Drawn lines", "Líneas dibujadas", nullptr},
    {"Guides", "Guías", nullptr},
    {"Points", "Puntos", nullptr},
    {"Labels", "Etiquetas", nullptr},
    {"Groups", "Grupos", nullptr},
    {"Components", "Componentes", nullptr},
    {"Size", "Tamaño", nullptr},
    {"Unit", "Unidad", nullptr},
    {"Editing", "Edición", nullptr},
    {"Not editing a component", "Sin editar ningún componente", nullptr},
    {"Editing this component", "Editando este componente", nullptr},
    {"Click a face, edge, vertex, point, drawn line or guide to see what it measures.",
     "Haz clic en una cara, arista, vértice, punto, línea dibujada o guía para ver qué mide.",
     nullptr},
    {"face", "cara", nullptr},
    {"faces", "caras", nullptr},
    {"edge", "arista", nullptr},
    {"edges", "aristas", nullptr},
    {"vertex", "vértice", nullptr},
    {"vertices", "vértices", nullptr},
    {"point", "punto", nullptr},
    {"points", "puntos", nullptr},
    {"drawn line", "línea dibujada", nullptr},
    {"drawn lines", "líneas dibujadas", nullptr},
    {"guide", "guía", nullptr},
    {"guides", "guías", nullptr},
    {"text label", "etiqueta de texto", nullptr},
    {"text labels", "etiquetas de texto", nullptr},
    {"dimension", "cota", nullptr},
    {"dimensions", "cotas", nullptr},
    {"Label text", "Texto de la etiqueta", nullptr},
    {"Edit the selected text label", "Editar la etiqueta de texto seleccionada", nullptr},
    {"Total area: <b>%1</b>", "Área total: <b>%1</b>", nullptr},
    {"Total length: <b>%1</b>", "Longitud total: <b>%1</b>", nullptr},
    {"Extent: <b>%1</b>", "Extensión: <b>%1</b>", nullptr},
    {"Below the ground: <b>%1</b>", "Bajo el suelo: <b>%1</b>", nullptr},
    {"Length: %1", "Longitud: %1", nullptr},
    {"Start: %1", "Inicio: %1", nullptr},
    {"End: %1", "Fin: %1", nullptr},
    {"Faces on this edge: %1", "Caras en esta arista: %1", nullptr},
    {"Area: <b>%1</b>", "Área: <b>%1</b>", nullptr},
    {"Perimeter: %1", "Perímetro: %1", nullptr},
    {"Sides: %1", "Lados: %1", nullptr},
    {"Openings: %1", "Huecos: %1", nullptr},
    {"Normal: (%1, %2, %3)", "Normal: (%1, %2, %3)", nullptr},
    {"In: <b>%1</b>", "Dentro de: <b>%1</b>", nullptr},
    {"Position: %1", "Posición: %1", nullptr},
    {"Faces at this point: %1", "Caras en este punto: %1", nullptr},

    // --- Materials panel ----------------------------------------------------
    {"&Materials", "&Materiales", nullptr},
    {"Materials", "Materiales", nullptr},
    {"Show the materials panel for the selected faces.",
     "Muestra el panel de materiales para las caras seleccionadas.", nullptr},
    {"Minimize materials", "Minimizar materiales", nullptr},
    {"Colors", "Colores", nullptr},
    {"Wood", "Madera", nullptr},
    {"Surfaces", "Superficies", nullptr},
    {"Preview", "Vista previa", nullptr},
    {"Hover a swatch to preview.", "Pasa el cursor por una muestra para verla.", nullptr},
    {"Plain", "Liso", nullptr},
    {"Oak", "Roble", nullptr},
    {"Walnut", "Nogal", nullptr},
    {"Pine", "Pino", nullptr},
    {"Mahogany", "Caoba", nullptr},
    {"Brick", "Ladrillo", nullptr},
    {"Concrete", "Hormigón", nullptr},
    {"Patterns", "Patrones", nullptr},
    {"Checker", "Damero", nullptr},
    {"Stripes", "Rayas", nullptr},
    {"Herringbone", "Espiga", nullptr},
    {"Colour", "Color", nullptr},
    {"White", "Blanco", nullptr},
    {"Stone", "Piedra", nullptr},
    {"Graphite", "Grafito", nullptr},
    {"Red", "Rojo", nullptr},
    {"Ochre", "Ocre", nullptr},
    {"Green", "Verde", nullptr},
    {"Blue", "Azul", nullptr},
    {"Teal", "Verde azulado", nullptr},
    {"Clear the fill and go back to the face's own colour.",
     "Quita el relleno y vuelve al color propio de la cara.", nullptr},
    {"Give the selection a procedural oak board.",
     "Da a la selección una tabla de roble procedural.", nullptr},
    {"Give the selection a procedural walnut board.",
     "Da a la selección una tabla de nogal procedural.", nullptr},
    {"Give the selection a procedural pine board.",
     "Da a la selección una tabla de pino procedural.", nullptr},
    {"Give the selection a procedural mahogany board.",
     "Da a la selección una tabla de caoba procedural.", nullptr},
    {"Give the selection a procedural brick wall.",
     "Da a la selección un muro de ladrillo procedural.", nullptr},
    {"Give the selection a procedural concrete surface.",
     "Da a la selección una superficie de hormigón procedural.", nullptr},
    {"Give the selection a charcoal and bone checkerboard.",
     "Da a la selección un damero de carbón y hueso.", nullptr},
    {"Give the selection diagonal teal stripes.",
     "Da a la selección rayas diagonales verde azulado.", nullptr},
    {"Give the selection a herringbone parquet.",
     "Da a la selección un parqué en espiga.", nullptr},
    {"Pick a custom colour for the selection.",
     "Elige un color personalizado para la selección.", nullptr},
    {"Apply", "Aplicar", nullptr},
    {"Click a swatch to fill the selection, and the Paint tool paints faces with it.",
     "Haz clic en una muestra para rellenar la selección; la herramienta Pintar pinta caras "
     "con ella.", nullptr},
    {"Select faces to fill.", "Selecciona caras para rellenar.", nullptr},
    {"Plain · %n face(s)", "Liso · %n cara", "Liso · %n caras"},
    {"Oak · %n face(s)", "Roble · %n cara", "Roble · %n caras"},
    {"Walnut · %n face(s)", "Nogal · %n cara", "Nogal · %n caras"},
    {"Pine · %n face(s)", "Pino · %n cara", "Pino · %n caras"},
    {"Mahogany · %n face(s)", "Caoba · %n cara", "Caoba · %n caras"},
    {"Brick · %n face(s)", "Ladrillo · %n cara", "Ladrillo · %n caras"},
    {"Concrete · %n face(s)", "Hormigón · %n cara", "Hormigón · %n caras"},
    {"Checker · %n face(s)", "Damero · %n cara", "Damero · %n caras"},
    {"Stripes · %n face(s)", "Rayas · %n cara", "Rayas · %n caras"},
    {"Herringbone · %n face(s)", "Espiga · %n cara", "Espiga · %n caras"},
    {"Colour · %n face(s)", "Color · %n cara", "Color · %n caras"},
    {"Mixed materials · %n face(s)", "Materiales mezclados · %n cara",
     "Materiales mezclados · %n caras"},
    {"%1 applied.", "%1 aplicado.", nullptr},
    {"Grain", "Veta", nullptr},
    {"Object", "Objeto", nullptr},
    {"This face", "Esta cara", nullptr},
    {"Where the grain choice applies: the group or component, or only the selected faces.",
     "Dónde se aplica la veta: al grupo o componente, o solo a las caras seleccionadas.",
     nullptr},
    {"Auto", "Automática", nullptr},
    {"Along X", "A lo largo de X", nullptr},
    {"Along Y", "A lo largo de Y", nullptr},
    {"Along Z", "A lo largo de Z", nullptr},
    {"Which way the grain runs through the selected group or component. Auto follows the "
     "shape.",
     "Hacia dónde corre la veta del grupo o componente seleccionado. Automática sigue la "
     "forma.", nullptr},
    {"Which way the grain runs through the selected faces. Auto follows the group or shape.",
     "Hacia dónde corre la veta de las caras seleccionadas. Automática sigue el grupo o la "
     "forma.", nullptr},
    {"Group the faces or make a component to choose their grain.",
     "Agrupa las caras o crea un componente para elegir su veta.", nullptr},
    {"Grain direction set.", "Dirección de la veta establecida.", nullptr},
    {"Grain follows the shape again.", "La veta vuelve a seguir la forma.", nullptr},

    // --- Start window -------------------------------------------------------
    {"New project", "Proyecto nuevo", nullptr},
    {"Browse…", "Examinar…", nullptr},
    {"Name", "Nombre", nullptr},
    {"Folder", "Carpeta", nullptr},
    {"The project is saved as a .wb file in this folder.",
     "El proyecto se guarda como archivo .wb en esta carpeta.", nullptr},
    {"Create project", "Crear proyecto", nullptr},
    {"Cancel", "Cancelar", nullptr},
    {"Choose a folder", "Elegir una carpeta", nullptr},
    {"Give the project a name.", "Ponle un nombre al proyecto.", nullptr},
    {"That folder does not exist. Pick an existing folder.",
     "Esa carpeta no existe. Elige una carpeta existente.", nullptr},
    {"A project called %1 already exists in that folder.",
     "Ya existe un proyecto llamado %1 en esa carpeta.", nullptr},
    {"Sketch in 3D: draw a shape, then push it into a solid.",
     "Boceta en 3D: dibuja una forma y empújala hasta convertirla en un sólido.", nullptr},
    {"RECENT PROJECTS", "PROYECTOS RECIENTES", nullptr},
    {"Recent projects", "Proyectos recientes", nullptr},
    {"No recent projects yet.\nStart a new project, or open one from your files.",
     "Aún no hay proyectos recientes.\nCrea un proyecto nuevo o abre uno de tus archivos.",
     nullptr},
    {"Open project…", "Abrir proyecto…", nullptr},
    {"A project holds everything you draw. Double-click a recent project to open it.",
     "Un proyecto contiene todo lo que dibujas. Haz doble clic en un proyecto reciente para "
     "abrirlo.",
     nullptr},
    {"START A PROJECT", "CREAR UN PROYECTO", nullptr},
    {"Delete File…", "Eliminar archivo…", nullptr},
    {"Remove from Recent Projects", "Quitar de proyectos recientes", nullptr},
    {"Delete File", "Eliminar archivo", nullptr},
    {"Delete “%1” from disk?\n\nThis cannot be undone.",
     "¿Eliminar «%1» del disco?\n\nEsto no se puede deshacer.", nullptr},
    {"Remove “%1” from the recent projects?\n\nThe file stays on disk.",
     "¿Quitar «%1» de los proyectos recientes?\n\nEl archivo permanece en el disco.", nullptr},
    {"Could not delete “%1”.", "No se pudo eliminar «%1».", nullptr},
    {"Select all", "Seleccionar todo", nullptr},
    {"Clear selection", "Quitar selección", nullptr},
    {"Remove from List", "Quitar de la lista", nullptr},
    {"Delete Files…", "Eliminar archivos…", nullptr},
    {"No projects selected", "Ningún proyecto seleccionado", nullptr},
    {"%n selected", "%n seleccionado", "%n seleccionados"},
    {"Remove %n project(s) from the recent projects?\n\nThe files stay on disk.",
     "¿Quitar %n proyecto de los proyectos recientes?\n\nEl archivo permanece en el disco.",
     "¿Quitar %n proyectos de los proyectos recientes?\n\nLos archivos permanecen en el disco."},
    {"Delete Files", "Eliminar archivos", nullptr},
    {"Delete %n project file(s) from disk?\n\nThis cannot be undone.",
     "¿Eliminar %n archivo de proyecto del disco?\n\nEsto no se puede deshacer.",
     "¿Eliminar %n archivos de proyecto del disco?\n\nEsto no se puede deshacer."},
    {"Could not delete: %1", "No se pudo eliminar: %1", nullptr},

    // --- Tool names, also the palette's labels ---------------------------------
    {"View", "Vista", nullptr},
    {"Select", "Seleccionar", nullptr},
    {"Eraser", "Borrador", nullptr},
    {"Paint", "Pintar", nullptr},
    {"Paint: click a face to fill it with the chosen colour or texture",
     "Pintar: haz clic en una cara para rellenarla con el color o la textura elegidos",
     nullptr},
    {"Line", "Línea", nullptr},
    {"Rectangle", "Rectángulo", nullptr},
    {"Circle", "Círculo", nullptr},
    {"Arc", "Arco", nullptr},
    {"Polygon", "Polígono", nullptr},
    {"Move", "Mover", nullptr},
    {"Mate", "Encajar", nullptr},
    {"Rotate", "Girar", nullptr},
    {"Scale", "Escalar", nullptr},
    {"Tape Measure", "Cinta métrica", nullptr},
    {"Protractor", "Transportador", nullptr},
    {"Joint", "Unión", nullptr},
    {"Board", "Tabla", nullptr},
    {"Offset", "Desfase", nullptr},
    {"Fillet", "Redondeo", nullptr},
    {"Text", "Texto", nullptr},
    {"More", "Más", nullptr},
    {"More tools", "Más herramientas", nullptr},
    {"Close tools", "Cerrar herramientas", nullptr},

    // --- Inference: the snap kinds ---------------------------------------------
    {"Endpoint", "Punto final", nullptr},
    {"Point", "Punto", nullptr},
    {"Midpoint", "Punto medio", nullptr},
    {"On Edge", "En arista", nullptr},
    {"Side Panels", "Paneles laterales", nullptr},
    {"Intersection", "Intersección", nullptr},
    {"Perpendicular", "Perpendicular", nullptr},
    {"On Axis", "En eje", nullptr},
    {"On Face", "En cara", nullptr},
    {"On Guide", "En guía", nullptr},
    {"Ground Plane", "Plano de suelo", nullptr},
    {"End to end", "Extremo con extremo", nullptr},
    {"Face to face", "Cara con cara", nullptr},
    {"Flush side", "Lado enrasado", nullptr},
    {"Joint seat", "Asiento de unión", nullptr},
    {"Corner joint", "Esquina", nullptr},
    {"Notch match", "Encaje de muesca", nullptr},
    {"%1 · %2", "%1 · %2", nullptr},

    // --- Drawing tools' status lines -------------------------------------------
    {"Line: click the start point", "Línea: haz clic en el punto de inicio", nullptr},
    {"Line: click the end point, or type a length (click here again to leave a point)",
     "Línea: haz clic en el punto final o escribe una longitud (haz clic otra vez aquí para "
     "dejar un punto)",
     nullptr},
    {"Line: click again to leave a point here, or move to draw",
     "Línea: haz clic otra vez aquí para dejar un punto, o mueve para dibujar", nullptr},
    {"Line: %1 - click the end point, or type a length",
     "Línea: %1 - haz clic en el punto final o escribe una longitud", nullptr},
    {"(direction locked, release Shift to change it)",
     "(dirección bloqueada; suelta Mayús para cambiarla)", nullptr},
    {"Rectangle: type a new width,depth to resize the last one",
     "Rectángulo: escribe un nuevo ancho,profundidad para cambiar el tamaño del último",
     nullptr},
    {"Rectangle: click the first corner", "Rectángulo: haz clic en la primera esquina", nullptr},
    {"Rectangle: refused - no face could be added there",
     "Rectángulo: rechazado - no se pudo añadir ninguna cara ahí", nullptr},
    {"Rectangle: click the opposite corner, or type width,depth - add a height for a box",
     "Rectángulo: haz clic en la esquina opuesta o escribe ancho,profundidad; añade una altura "
     "para una caja", nullptr},
    {"Rectangle: %1 x %2 - click the opposite corner, or type width,depth - add a height for a "
     "box",
     "Rectángulo: %1 x %2 - haz clic en la esquina opuesta o escribe ancho,profundidad; añade "
     "una altura para una caja", nullptr},
    {"Type width,depth — for example 20,30 in %1 — or one length for a square, or "
     "width,depth,height to make a box",
     "Escribe ancho,profundidad — por ejemplo 20,30 en %1 — o una sola medida para un cuadrado, "
     "o ancho,profundidad,altura para hacer una caja", nullptr},
    {"Select: click a face, edge, vertex, point, drawn line, guide or dimension, or drag a box",
     "Seleccionar: haz clic en una cara, arista, vértice, punto, línea dibujada, guía o cota, o "
     "arrastra un recuadro",
     nullptr},
    {"Select: %n entity selected - Shift-click to add or remove, M to move",
     "Seleccionar: %n entidad seleccionada - Mayús+clic para añadir o quitar, M para mover",
     "Seleccionar: %n entidades seleccionadas - Mayús+clic para añadir o quitar, M para mover"},
    {"Select: %n entity selected - Shift-click to add or remove, M to move (Alt to copy)",
     "Seleccionar: %n entidad seleccionada - Mayús+clic para añadir o quitar, M para mover "
     "(Alt para copiar)",
     "Seleccionar: %n entidades seleccionadas - Mayús+clic para añadir o quitar, M para mover "
     "(Alt para copiar)"},
    {"Move: click a face, edge, vertex, point, or drawn line",
     "Mover: haz clic en una cara, arista, vértice, punto o línea dibujada", nullptr},
    {"Copy: click a base point", "Copiar: haz clic en un punto base", nullptr},
    {"Move: click a base point", "Mover: haz clic en un punto base", nullptr},
    {"Mate: click a face on the board to move, then the point on the face it should lie on",
     "Encajar: haz clic en una cara del tablero que se mueve y luego en el punto de la cara "
     "sobre la que debe apoyarse",
     nullptr},
    {"Mate: click a face parallel to one of the board's faces - Esc cancels",
     "Encajar: haz clic en una cara paralela a alguna cara del tablero - Esc cancela", nullptr},
    {"Mate: click to lay the board flat on this face - Esc cancels",
     "Encajar: haz clic para apoyar el tablero en esta cara - Esc cancela", nullptr},
    {"Mate: click a face of a board to move",
     "Encajar: haz clic en la cara de un tablero para moverlo", nullptr},
    {"Mate: the board needs a face parallel to that one - turn the board first",
     "Encajar: el tablero necesita una cara paralela a esa - gira primero el tablero", nullptr},
    {"Array: type *N to repeat the last copy (for example *5), or click a base point to move",
     "Matriz: escribe *N para repetir la última copia (por ejemplo *5) o haz clic en un punto "
     "base para mover",
     nullptr},
    {"Type *N with a whole number of at least 2, for example *5.",
     "Escribe *N con un número entero de al menos 2, por ejemplo *5.", nullptr},
    {"An array can have at most %1 copies.", "Una matriz puede tener como máximo %1 copias.",
     nullptr},
    {"Place a copy with Alt first, then type *N to array it.",
     "Coloca primero una copia con Alt, luego escribe *N para repetirla en matriz.", nullptr},
    {"Array: type *N to repeat the last rotated copy (for example *5), or click a pivot to "
     "rotate",
     "Matriz: escribe *N para repetir la última copia girada (por ejemplo *5) o haz clic en un "
     "pivote para girar",
     nullptr},
    {"Rotate copy: click the pivot (an edge or face sets the axis)",
     "Girar copia: haz clic en el pivote (una arista o una cara fija el eje)", nullptr},
    {"Rotate copy: %1 - click a point to set the angle, or type degrees",
     "Girar copia: %1 - haz clic en un punto para fijar el ángulo o escribe grados", nullptr},
    {"Copy %1 freely, below the ground included - click the target point, or type a distance",
     "Copiar %1 libremente, incluso bajo el suelo - haz clic en el punto de destino o escribe "
     "una distancia",
     nullptr},
    {"Move %1 freely, below the ground included - click the target point, or type a distance, "
     "or hold Alt to copy",
     "Mover %1 libremente, incluso bajo el suelo - haz clic en el punto de destino, escribe "
     "una distancia o mantén Alt para copiar",
     nullptr},
    {"Copy %1 freely - board snaps are off while Shift is held",
     "Copiar %1 libremente - los ajustes a tableros están desactivados mientras mantienes "
     "Shift",
     nullptr},
    {"Move %1 freely - board snaps are off while Shift is held",
     "Mover %1 libremente - los ajustes a tableros están desactivados mientras mantienes "
     "Shift",
     nullptr},
    {"Copy %1 down - click to drop it, type a distance, or hold Ctrl to go below the ground",
     "Copiar %1 hacia abajo - haz clic para dejarlo, escribe una distancia o mantén Ctrl "
     "para bajar del suelo",
     nullptr},
    {"Move %1 down - click to drop it, type a distance, hold Alt to copy, or hold Ctrl to go "
     "below the ground",
     "Mover %1 hacia abajo - haz clic para dejarlo, escribe una distancia, mantén Alt para "
     "copiar o mantén Ctrl para bajar del suelo",
     nullptr},
    {"Copy %1 - click the target point, type a distance, or hold Ctrl to go below the ground",
     "Copiar %1 - haz clic en el punto de destino, escribe una distancia o mantén Ctrl para "
     "bajar del suelo",
     nullptr},
    {"Move %1 - click the target point, type a distance, hold Alt to copy, or hold Ctrl to go "
     "below the ground",
     "Mover %1 - haz clic en el punto de destino, escribe una distancia, mantén Alt para "
     "copiar o mantén Ctrl para bajar del suelo",
     nullptr},
    {"Soften Edges", "Suavizar aristas", nullptr},
    {"Harden Edges", "Endurecer aristas", nullptr},
    {"Eraser: click or drag across geometry to remove it",
     "Borrador: haz clic o arrastra sobre la geometría para quitarla", nullptr},
    {"%1: radius %2 - type a new radius to resize the last one",
     "%1: radio %2 - escribe un nuevo radio para cambiar el tamaño del último", nullptr},
    {"%1: click the centre", "%1: haz clic en el centro", nullptr},
    {"%1: radius %2 - click a point on the edge, or type a radius",
     "%1: radio %2 - haz clic en un punto del borde o escribe un radio", nullptr},
    {"Arc: click the start", "Arco: haz clic en el inicio", nullptr},
    {"Arc: click the end", "Arco: haz clic en el final", nullptr},
    {"Arc: move the bulge and click, or type the bulge distance",
     "Arco: mueve la curvatura y haz clic, o escribe la distancia de curvatura", nullptr},
    {"Push/Pull: click a face to move it (Ctrl: stand a new volume on it)",
     "Empujar/Tirar: haz clic en una cara para moverla (Ctrl: levanta un volumen nuevo "
     "sobre ella)",
     nullptr},
    {"Push/Pull %1 - type a new distance to adjust the last pull",
     "Empujar/Tirar %1 - escribe una nueva distancia para ajustar el último empuje",
     nullptr},
    {"Push/Pull %1 - a new volume, aligned with a face, or type a distance",
     "Empujar/Tirar %1 - un volumen nuevo, alineado con una cara, o escribe una distancia",
     nullptr},
    {"Push/Pull %1 - the face, aligned with a face, or type a distance",
     "Empujar/Tirar %1 - la cara, alineada con una cara, o escribe una distancia", nullptr},
    {"Push/Pull %1 - a new volume, click to finish, or type a distance",
     "Empujar/Tirar %1 - un volumen nuevo, haz clic para terminar o escribe una distancia",
     nullptr},
    {"Push/Pull %1 - the face, click to finish, or type a distance",
     "Empujar/Tirar %1 - la cara, haz clic para terminar o escribe una distancia",
     nullptr},
    {"Push/Pull: refused - the faces beside it would fold over at that distance",
     "Empujar/Tirar: rechazado - las caras de al lado se plegarían a esa distancia",
     nullptr},
    {"Push/Pull: refused - a wall would land in the plane of a face beside it",
     "Empujar/Tirar: rechazado - una pared quedaría en el plano de una cara de al lado",
     nullptr},
    {"Push/Pull: refused - the push would pass through another part",
     "Empujar/Tirar: rechazado - el empuje atravesaría otra pieza",
     nullptr},
    {"Push/Pull: refused - the far face would land on one that is already there",
     "Empujar/Tirar: rechazado - la cara del fondo quedaría sobre una que ya existe",
     nullptr},
    {"Push/Pull: refused - the recess would pass through the solid and leave no "
     "floor",
     "Empujar/Tirar: rechazado - el hueco atravesaría el sólido y no dejaría fondo",
     nullptr},
    {"Push/Pull: refused - a face with an opening cannot be stepped yet",
     "Empujar/Tirar: rechazado - una cara con un hueco todavía no se puede escalonar",
     nullptr},
    {"Push/Pull: refused - a curved or smoothed surface cannot be pushed or pulled",
     "Empujar/Tirar: rechazado - una superficie curva o suavizada no se puede empujar ni tirar",
     nullptr},
    {"Push/Pull: refused - the new faces could not be joined to the ones already "
     "there",
     "Empujar/Tirar: rechazado - las caras nuevas no se pudieron unir a las que ya hay",
     nullptr},
    {"Push/Pull: refused - the face could not be moved",
     "Empujar/Tirar: rechazado - la cara no se pudo mover", nullptr},
    {"Fillet: click an edge to round", "Redondeo: haz clic en una arista para redondearla",
     nullptr},
    {"Fillet: %1 — click to commit, or type radius",
     "Redondeo: %1 — haz clic para aplicarlo o escribe un radio", nullptr},
    {"Fillet: refused — an open edge has no second face to round into",
     "Redondeo: rechazado — una arista abierta no tiene segunda cara donde redondear",
     nullptr},
    {"Fillet: refused — those two faces are flat against each other",
     "Redondeo: rechazado — esas dos caras están planas una contra otra", nullptr},
    {"Fillet: refused — that edge is concave, so a round would dig in",
     "Redondeo: rechazado — esa arista es cóncava, así que el redondeo se metería dentro",
     nullptr},
    {"Fillet: refused — the radius is too big for the faces beside it",
     "Redondeo: rechazado — el radio es demasiado grande para las caras de al lado",
     nullptr},
    {"Fillet: refused — an edge on an opening cannot be rounded yet",
     "Redondeo: rechazado — una arista de un hueco todavía no se puede redondear",
     nullptr},
    {"Fillet: refused — the corner at this end is already rounded",
     "Redondeo: rechazado — la esquina de este extremo ya está redondeada", nullptr},
    {"Fillet: refused — the corner could not be built",
     "Redondeo: rechazado — la esquina no se pudo construir", nullptr},
    {"Offset: click a face to offset", "Desfase: haz clic en una cara para desfasarla",
     nullptr},
    {"Offset %1 - type a new distance to adjust the last offset",
     "Desfase %1 - escribe una nueva distancia para ajustar el último desfase", nullptr},
    {"Offset: %1 - click to finish, or type a distance (negative goes inward)",
     "Desfase: %1 - haz clic para terminar o escribe una distancia (negativa va hacia "
     "dentro)",
     nullptr},
    {"Position Camera: click where the camera should stand  ·  Esc cancels",
     "Posicionar cámara: haz clic donde debe situarse la cámara  ·  Esc cancela", nullptr},
    {"Position Camera: pick a point away from the view centre",
     "Posicionar cámara: elige un punto lejos del centro de la vista", nullptr},
    {"Look Around: drag to turn the view  ·  Esc ends",
     "Mirar alrededor: arrastra para girar la vista  ·  Esc termina", nullptr},
    {"Orbit: drag to turn the view around its centre  ·  Esc ends",
     "Órbita: arrastra para girar la vista alrededor de su centro  ·  Esc termina", nullptr},
    {"Walk: drag to walk, Ctrl runs, Shift moves up/down, Alt ignores collision  ·  Esc ends",
     "Caminar: arrastra para avanzar, Ctrl corre, Mayús sube y baja, Alt ignora las colisiones  ·  "
     "Esc termina",
     nullptr},
    {"Tape Measure: click the start point",
     "Cinta métrica: haz clic en el punto de inicio", nullptr},
    {"Tape Measure: %1 - click the next start point",
     "Cinta métrica: %1 - haz clic en el siguiente punto de inicio", nullptr},
    {"Tape Measure: %1 - click the end point to leave a guide",
     "Cinta métrica: %1 - haz clic en el punto final para dejar una guía", nullptr},
    {"Tape Measure: %1 - click to place the dimension, Esc for the guide only",
     "Cinta métrica: %1 - haz clic para colocar la cota, Esc deja solo la guía", nullptr},
    {"Tape Measure: %1 - move off the line to place the dimension, or click to measure again",
     "Cinta métrica: %1 - sepárate de la línea para colocar la cota, o haz clic para medir de "
     "nuevo",
     nullptr},
    {"Protractor: click the corner of the angle",
     "Transportador: haz clic en el vértice del ángulo", nullptr},
    {"Protractor: click a point along the first edge",
     "Transportador: haz clic en un punto a lo largo de la primera arista", nullptr},
    {"Protractor: %1 - move to read the angle, then click to leave a guide",
     "Transportador: %1 - mueve para leer el ángulo y luego haz clic para dejar una guía",
     nullptr},
    {"Protractor: %1 - click the corner to measure another angle",
     "Transportador: %1 - haz clic en el vértice para medir otro ángulo", nullptr},
    {"Joint: click a board face to cut a stopped groove - [ ] changes the preset",
     "Unión: haz clic en una cara del tablero para cortar una ranura con topes - [ ] cambia el "
     "tipo",
     nullptr},
    {"Joint: click a board face to cut a rabbet - [ ] changes the preset",
     "Unión: haz clic en una cara del tablero para cortar un rebaje - [ ] cambia el tipo",
     nullptr},
    {"Joint: click a board face to cut a through dado - [ ] changes the preset",
     "Unión: haz clic en una cara del tablero para cortar una caja pasante - [ ] cambia el tipo",
     nullptr},
    {"Joint: click a board face to cut a half-lap notch - [ ] changes the preset",
     "Unión: haz clic en una cara del tablero para cortar una muesca a media madera - [ ] "
     "cambia el tipo",
     nullptr},
    {"Joint: click a board end face to cut a dovetail socket - [ ] changes the preset",
     "Unión: haz clic en el extremo del tablero para cortar una caja de cola de milano - [ ] "
     "cambia el tipo",
     nullptr},
    {"Joint: click a board face to cut a mortise - [ ] changes the preset",
     "Unión: haz clic en una cara del tablero para cortar una mortaja - [ ] cambia el tipo",
     nullptr},
    {"Joint: click a board end face to cut a centered tenon - [ ] changes the preset",
     "Unión: haz clic en el extremo del tablero para cortar una espiga centrada - [ ] cambia "
     "el tipo",
     nullptr},
    {"Joints", "Uniones", nullptr},
    {"Rabbet", "Rebaje", nullptr},
    {"Groove", "Ranura", nullptr},
    {"Dado", "Caja", nullptr},
    {"Half lap", "Media madera", nullptr},
    {"Dovetail", "Cola de milano", nullptr},
    {"Width", "Anchura", nullptr},
    {"Depth", "Profundidad", nullptr},
    {"Half", "Mitad", nullptr},
    {"Minimize joints", "Minimizar uniones", nullptr},
    {"Pick a joint, then click a board face. [ and ] cycle presets; while hovering, ← and → "
     "turn the joint, Shift+wheel sizes it and Ctrl+wheel deepens it; on a touchpad Alt + swipe "
     "sizes it and Alt + Ctrl + swipe deepens it. After the first pattern cut, Cut matching "
     "unlocks; click it or press M to cut the pins on the mating board.",
     "Elige una unión y luego haz clic en una cara del tablero. [ y ] cambian de tipo; con el "
     "cursor sobre la cara, ← y → giran la unión, Mayús+rueda cambia la anchura y Ctrl+rueda la "
     "profundidad; en un panel táctil, Alt + gesto cambia el tamaño y Alt + Ctrl + gesto la "
     "profundidad. Tras el primer patrón, Cortar correspondientes se desbloquea; haz clic o "
     "pulsa M para cortar las espigas en la tabla pareja.",
     nullptr},
    {"Cut a %1 with the Joint tool.",
     "Corta un %1 con la herramienta Unión.", nullptr},
    {"Width across the face. Half asks for half the face.",
     "Anchura sobre la cara. Mitad pide la mitad de la cara.", nullptr},
    {"How far the joint cuts into the board.",
     "Cuánto penetra la unión en el tablero.", nullptr},
    {"Show the joint presets for the Joint tool.",
     "Muestra los tipos de unión para la herramienta Unión.", nullptr},
    {"Board %1, %2 long - move over the ground or a face to place, or type a length",
     "Tabla %1, %2 de largo - mueve sobre el suelo o una cara para colocarla, o escribe una "
     "longitud",
     nullptr},
    {"Board %1, %2 long - click to place, type length, [ ] changes size",
     "Tabla %1, %2 de largo - haz clic para colocar, escribe la longitud, [ ] cambia el tamaño",
     nullptr},
    {"Board takes a single length.", "Tabla usa una sola longitud.", nullptr},
    {"Move over the ground or a face to place a board.",
     "Mueve el cursor sobre el suelo o una cara para colocar una tabla.", nullptr},
    {"That length was not usable.", "Esa longitud no se pudo usar.", nullptr},
    {"Joint: that joint does not fit on this face - move nearer an edge or type smaller "
     "dimensions",
     "Unión: esa unión no cabe en esta cara - acércate a una arista o escribe medidas menores",
     nullptr},
    {"Joint takes a width, or width,depth.",
     "Unión usa una anchura, o anchura,profundidad.", nullptr},
    {" - centred on the face", " - centrado en la cara", nullptr},
    {"  ·  on a touchpad, Alt + swipe sizes it and Alt + Ctrl + swipe deepens it",
     "  ·  en un panel táctil, Alt + gesto cambia el tamaño y Alt + Ctrl + gesto cambia la "
     "profundidad",
     nullptr},
    {"Joint: refused - the cut would pass through the board and leave no floor",
     "Unión: rechazada - el corte atravesaría el tablero y no dejaría fondo", nullptr},
    {"Joint: refused - a face with an opening cannot carry this joint",
     "Unión: rechazada - una cara con una abertura no admite esta unión", nullptr},
    {"Joint: refused - the new faces could not be joined to the board",
     "Unión: rechazada - las caras nuevas no se pudieron unir al tablero", nullptr},
    {"Joint: refused - the cut cannot open along that edge",
     "Unión: rechazada - el corte no puede abrirse por esa arista", nullptr},
    {"Joint: refused - the faces beside the cut would fold over",
     "Unión: rechazada - las caras junto al corte se doblarían", nullptr},
    {"Joint: refused - the cut would land on a face already there",
     "Unión: rechazada - el corte aterrizaría sobre una cara que ya existe", nullptr},
    {"Joint: refused - the cut would pass through another part",
     "Unión: rechazada - el corte atravesaría otra pieza", nullptr},
    {"Joint: refused - the joint could not be cut",
     "Unión: rechazada - no se pudo cortar la unión", nullptr},
    {"Text: click the point to label",
     "Texto: haz clic en el punto que quieres etiquetar", nullptr},     {"Text: click where the label goes", "Texto: haz clic donde va la etiqueta", nullptr},
    {"Text: type the label and press Enter", "Texto: escribe la etiqueta y pulsa Intro",
     nullptr},
    {"Rotate: select something, then click the pivot",
     "Girar: selecciona algo y luego haz clic en el pivote", nullptr},
    {"Rotate: click the pivot (an edge or face sets the axis)",
     "Girar: haz clic en el pivote (una arista o una cara fija el eje)", nullptr},
    {"Rotate: %1 - click a point to set the angle, or type degrees",
     "Girar: %1 - haz clic en un punto para fijar el ángulo o escribe grados", nullptr},
    {"Scale: select something, then click the pivot",
     "Escalar: selecciona algo y luego haz clic en el pivote", nullptr},
    {"Scale: click the pivot point, or drag a coloured handle",
     "Escalar: haz clic en el punto de pivote o arrastra un tirador de color", nullptr},
    {"Scale: click a reference point to set the original size, or type a factor",
     "Escalar: haz clic en un punto de referencia para fijar el tamaño original o escribe "
     "un factor",
     nullptr},
    {"Scale: %1x - click a point to set the size, or type a factor (x,y,z for per-axis)",
     "Escalar: %1x - haz clic en un punto para fijar el tamaño o escribe un factor "
     "(x,y,z para por eje)",
     nullptr},

    // --- Woodworking cards: boards, router bits, joint families ----------------
    {"Router", "Fresadora", nullptr},
    {"&Router", "&Fresadora", nullptr},
    {"Show the router bits for the Router tool.",
     "Muestra las fresas para la herramienta Fresadora.", nullptr},
    {"&Boards", "&Tablas", nullptr},
    {"Boards", "Tablas", nullptr},
    {"Show the board stock sizes for the Board tool.",
     "Muestra las medidas de tablas para la herramienta Tabla.", nullptr},
    {"Board stock", "Medidas de tabla", nullptr},
    {"Minimize board stock", "Minimizar medidas de tabla", nullptr},
    {"Stock", "Medidas", nullptr},
    {"Length", "Longitud", nullptr},
    {"How long the board is. The value is remembered for the next board.",
     "Cuánto mide la tabla. El valor se recuerda para la siguiente tabla.", nullptr},
    {"Pick stock, then click the ground or a face to place. Type a length or use [ and ] "
     "to change stock.",
     "Elige una medida y haz clic en el suelo o en una cara para colocar. Escribe una longitud "
     "o usa [ y ] para cambiar de medida.",
     nullptr},
    {"Place a %1 board.", "Coloca una tabla %1.", nullptr},
    {"Router bit", "Fresa de fresadora", nullptr},
    {"Minimize router bit", "Minimizar fresa", nullptr},
    {"Bit", "Fresa", nullptr},
    {"Round-over", "Redondeo", nullptr},
    {"Chamfer", "Chaflán", nullptr},
    {"Rabbeting", "Rebaje", nullptr},
    {"Radius", "Radio", nullptr},
    {"Width / radius", "Anchura / radio", nullptr},
    {"Leg", "Cateto", nullptr},
    {"Angle", "Ángulo", nullptr},
    {"Bearing face cue", "Indicador de cara de rodamiento", nullptr},
    {"Show the face a bearing would ride on. Use it to set up the same cut in the shop.",
     "Muestra la cara sobre la que rodaría un rodamiento. Úsala para preparar el mismo corte "
     "en el taller.", nullptr},
    {"Hover a straight convex edge, then click to cut. Tab swaps the reference face, "
     "[ and ] change bit; type a depth in the measurements box.",
     "Pasa sobre una arista recta convexa y haz clic para cortar. Tab cambia la cara de "
     "referencia, [ y ] cambian la fresa; escribe una profundidad en el cuadro de medidas.",
     nullptr},
    {"Reference face", "Cara de referencia", nullptr},
    {"Bearing face", "Cara de rodamiento", nullptr},
    {"Router takes a depth, or size,depth,angle.",
     "Fresadora usa una profundidad, o tamaño,profundidad,ángulo.", nullptr},
    {"Those router dimensions were not usable.",
     "Esas medidas de fresadora no son válidas.", nullptr},
    {"Router: hover a straight edge to preview a %1 cut - [ ] changes bit",
     "Fresadora: pasa sobre una arista recta para previsualizar un corte %1 - [ ] cambia la fresa",
     nullptr},
    {"Router: %1 at %2 - %3; click to cut, Tab swaps face, [ ] changes bit",
     "Fresadora: %1 a %2 - %3; haz clic para cortar, Tab cambia de cara, [ ] cambia la fresa",
     nullptr},
    {"Router: refused - that edge cannot take a router profile",
     "Fresadora: rechazada - esa arista no admite un perfil de fresado", nullptr},
    {"Router: refused - an open edge has no second face to guide the cut",
     "Fresadora: rechazada - una arista abierta no tiene segunda cara que guíe el corte",
     nullptr},
    {"Router: refused - the faces beside that edge are coplanar",
     "Fresadora: rechazada - las caras junto a esa arista son coplanares", nullptr},
    {"Router: refused - only a convex edge can be routed",
     "Fresadora: rechazada - solo se puede fresar una arista convexa", nullptr},
    {"Router: refused - a curved edge or face cannot be routed",
     "Fresadora: rechazada - no se puede fresar una arista o cara curva", nullptr},
    {"Router: refused - that edge is too short for the bit",
     "Fresadora: rechazada - esa arista es demasiado corta para la fresa", nullptr},
    {"Router: refused - the bit or depth is too large for the faces beside the edge",
     "Fresadora: rechazada - la fresa o la profundidad son demasiado grandes para las caras "
     "junto a la arista",
     nullptr},
    {"Router: refused - an edge on an opening cannot be routed",
     "Fresadora: rechazada - una arista de una abertura no se puede fresar", nullptr},
    {"Router: refused - the edge ends at a rounded corner",
     "Fresadora: rechazada - la arista termina en una esquina redondeada", nullptr},
    {"Router: refused - the profiled faces could not be built",
     "Fresadora: rechazada - no se pudieron construir las caras perfiladas", nullptr},
    {"Router: refused - the profile could not be cut",
     "Fresadora: rechazada - no se pudo cortar el perfil", nullptr},
    {"One joint", "Una unión", nullptr},
    {"Dovetails", "Colas de milano", nullptr},
    {"Box joint", "Unión de caja", nullptr},
    {"Joint type", "Tipo de unión", nullptr},
    {"Preset", "Preajuste", nullptr},
    {"Pattern", "Patrón", nullptr},
    {"pins", "espigas", nullptr},
    {"fingers", "dedos", nullptr},
    {"Count", "Cantidad", nullptr},
    {"Tail width", "Anchura de cola", nullptr},
    {"Pin width", "Anchura de espiga", nullptr},
    {"Finger width", "Anchura de dedo", nullptr},
    {"Gap width", "Anchura de hueco", nullptr},
    {"Flare angle", "Ángulo de inclinación", nullptr},
    {"Fit evenly", "Repartir por igual", nullptr},
    {"Space the tails and pins automatically across the face. Widths are set automatically; "
     "uncheck to set them yourself.",
     "Reparte las colas y espigas automáticamente por la cara. Las anchuras se calculan solas; "
     "desmarca la casilla para fijarlas.", nullptr},
    {"Width of each tail or finger. Ignored while Fit evenly is checked.",
     "Anchura de cada cola o dedo. Se ignora mientras Repartir por igual está marcado.", nullptr},
    {"Gap between tails or fingers. Ignored while Fit evenly is checked.",
     "Anchura de cada hueco. Se ignora mientras Repartir por igual está marcado.", nullptr},
    {"Mate cut", "Corte complementario", nullptr},
    {"Cut matching %1 (M)", "Cortar %1 correspondientes (M)", nullptr},
    {"Locked: cut the first pattern. This button then unlocks to cut the matching %1.",
     "Bloqueado: corta primero el patrón. Este botón se desbloquea después para cortar %1 "
     "correspondientes.",
     nullptr},
    {"On: click the mating board to cut the matching %1. Click again or press M to cut another "
     "pattern.",
     "Activado: haz clic en la tabla pareja para cortar %1 correspondientes. Haz clic otra vez o "
     "pulsa M para cortar otro patrón.",
     nullptr},
    {"Ready: click this or press M, then click the mating board to cut the matching %1.",
     "Listo: haz clic aquí o pulsa M y luego haz clic en la tabla pareja para cortar %1 "
     "correspondientes.",
     nullptr},
    {"Mate cut is on: click the mating board to cut %1",
     "Corte complementario activado: haz clic en la tabla pareja para cortar %1", nullptr},
    {"Joint: click a board end to cut a %1 pattern - the Joints card sets sockets "
     "and spacing",
     "Unión: haz clic en el extremo del tablero para cortar un patrón %1 - la tarjeta Uniones "
     "ajusta huecos y separación",
     nullptr},
    {"Joint: mate cut - click the mating board end to cut the matching half of the %1 pattern",
     "Unión: corte complementario - haz clic en el extremo de la tabla pareja para cortar la mitad "
     "correspondiente del patrón %1",
     nullptr},
    {"Joint: refused - the mating face must match the first board's width and height",
     "Unión: rechazada - la cara pareja debe coincidir en anchura y altura con el primer tablero",
     nullptr},
    {"Joint: refused - the pattern needs a positive count and widths",
     "Unión: rechazada - el patrón necesita una cantidad y anchuras positivas", nullptr},
    {"Joint: refused - that pattern does not fit across this face - use fewer sockets or "
     "smaller widths",
     "Unión: rechazada - ese patrón no cabe en esta cara - usa menos huecos o anchuras menores",
     nullptr},
    {"Joint: refused - the sockets would overlap at the far side - reduce the angle or count",
     "Unión: rechazada - los huecos se solaparían al fondo - reduce el ángulo o la cantidad",
     nullptr},
    {"Joint: refused - the pattern could not be laid out",
     "Unión: rechazada - no se pudo disponer el patrón", nullptr},
};

/// An English string that means different things in different places, so its
/// Spanish depends on the context it is read from. Everything else is looked up by
/// its English alone.
struct ContextEntry {
    const char* context;
    const char* source;
    const char* text;
    const char* plural;
};

const ContextEntry kSpanishInContext[] = {
    // "Parallel" is the parallel projection in the window and a snap kind in the
    // viewport: the same English cannot read the same in both places.
    {"Viewport", "Parallel", "En paralelo", nullptr},
};

/// The table as a map, built once. A prompt is looked up on every mouse move, so
/// the lookup must not walk the array.
const QHash<QString, const Entry*>& spanishIndex()
{
    static const QHash<QString, const Entry*> index = [] {
        QHash<QString, const Entry*> map;
        for (const Entry& entry : kSpanish) map.insert(QString::fromUtf8(entry.source), &entry);
        return map;
    }();
    return index;
}

/// The context-specific table: a handful of entries, so a scan of it costs
/// nothing beside the map lookup.
const ContextEntry* spanishIn(const char* context, const QString& source)
{
    if (!context) return nullptr;
    const QString wanted = QString::fromUtf8(context);
    for (const ContextEntry& entry : kSpanishInContext) {
        if (source != QString::fromUtf8(entry.source)) continue;
        if (wanted != QLatin1String(entry.context)) continue;
        return &entry;
    }
    return nullptr;
}

}  // namespace

QString spanishText(const char* context, const QString& source, int n)
{
    const char* chosen = nullptr;
    if (const ContextEntry* inContext = spanishIn(context, source))
        chosen = (n > 1 && inContext->plural) ? inContext->plural : inContext->text;

    if (!chosen) {
        const auto found = spanishIndex().constFind(source);
        if (found == spanishIndex().constEnd()) return {};
        const Entry* entry = found.value();
        chosen = (n > 1 && entry->plural) ? entry->plural : entry->text;
    }

    QString text = QString::fromUtf8(chosen);
    // Spanish counts inflect at one, and the source carries the number itself.
    if (n >= 0) text.replace(QStringLiteral("%n"), QString::number(n));
    return text;
}

}  // namespace wb
