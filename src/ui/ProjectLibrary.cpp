#include "ProjectLibrary.h"

#include <QCryptographicHash>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QOpenGLFramebufferObject>
#include <QOpenGLFunctions_3_3_Core>
#include <QSettings>
#include <QStandardPaths>
#include <QSurfaceFormat>

#include <algorithm>
#include <cmath>
#include <string>

#include <glm/glm.hpp>

#include "kernel/triangulate.h"
#include "io/document_io.h"
#include "model/document.h"
#include "render/Camera.h"
#include "render/MeshRenderer.h"

namespace {

constexpr int kMaxRecentProjects = 8;
constexpr char kRecentProjectsKey[] = "recentProjects";

QString normalisedPath(const QString& path)
{
    return QFileInfo(path).absoluteFilePath();
}

/// Where cached previews live. The application's own cache directory, keyed by
/// a hash of the project path, so no sidecar file appears next to the user's
/// document.
QString previewDirectory()
{
    const QString directory =
        QStandardPaths::writableLocation(QStandardPaths::CacheLocation) +
        QStringLiteral("/previews");
    QDir().mkpath(directory);
    return directory;
}

QString previewFile(const QString& projectPath)
{
    const QByteArray key = QCryptographicHash::hash(normalisedPath(projectPath).toUtf8(),
                                                    QCryptographicHash::Sha1)
                               .toHex();
    return previewDirectory() + QLatin1Char('/') + QString::fromLatin1(key) +
           QStringLiteral(".png");
}

/// Scales and centre-crops an image to the card's 16:10 shape. A viewport grab
/// is whatever shape the window had; the card is fixed.
QImage cardShape(const QImage& image)
{
    if (image.isNull()) return {};

    const QImage scaled = image.scaled(kPreviewWidth, kPreviewHeight,
                                       Qt::KeepAspectRatioByExpanding,
                                       Qt::SmoothTransformation);
    const int x = std::max(0, (scaled.width() - kPreviewWidth) / 2);
    const int y = std::max(0, (scaled.height() - kPreviewHeight) / 2);
    return scaled.copy(x, y, kPreviewWidth, kPreviewHeight).convertToFormat(QImage::Format_RGB32);
}

/// Renders the project's geometry with the same camera, mesh renderer and
/// background colour the viewport uses, into an offscreen framebuffer. This is
/// how a project that has never been seen by this version of the app still gets
/// a real preview.
QImage renderPreview(const QString& projectPath)
{
    wb::Document document;
    std::string error;
    if (!wb::loadDocumentFile(document, projectPath.toStdString(), &error)) {
        qWarning().noquote() << "ProjectLibrary: could not read a project for its preview:"
                             << QString::fromStdString(error);
        return {};
    }
    if (document.empty()) {
        qWarning() << "ProjectLibrary: project has nothing to preview,"
                   << document.mesh().faceCount() << "faces";
        return {};  // nothing drawn yet: the card shows its placeholder
    }

    QSurfaceFormat format;
    format.setRenderableType(QSurfaceFormat::OpenGL);
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    format.setDepthBufferSize(24);

    QOffscreenSurface surface;
    surface.setFormat(format);
    surface.create();
    if (!surface.isValid()) {
        qWarning() << "ProjectLibrary: no offscreen surface for a project preview";
        return {};
    }

    QOpenGLContext context;
    context.setFormat(format);
    if (!context.create() || !context.makeCurrent(&surface)) {
        qWarning() << "ProjectLibrary: could not create a GL context for a project preview";
        return {};
    }

    QImage image;
    {
        QOpenGLFunctions_3_3_Core gl;
        if (!gl.initializeOpenGLFunctions()) {
            qWarning() << "ProjectLibrary: OpenGL 3.3 core is unavailable for previews";
        } else {
            QOpenGLFramebufferObjectFormat fboFormat;
            fboFormat.setAttachment(QOpenGLFramebufferObject::CombinedDepthStencil);
            QOpenGLFramebufferObject fbo(kPreviewWidth, kPreviewHeight, fboFormat);
            if (!fbo.isValid() || !fbo.bind()) {
                qWarning() << "ProjectLibrary: could not create a framebuffer for a project preview";
            } else {
                MeshRenderer renderer;
                if (!renderer.initialize(&gl)) {
                    qWarning() << "ProjectLibrary: preview shaders failed to build";
                } else {
                    wb::RenderMesh mesh =
                        wb::triangulate(document.mesh(), document.faceGrainAxes());
                    for (const wb::Segment& segment : document.looseEdges()) {
                        for (const wb::Vec3& point : {segment.a, segment.b}) {
                            mesh.linePositions.push_back(point.x);
                            mesh.linePositions.push_back(point.y);
                            mesh.linePositions.push_back(point.z);
                        }
                    }

                    wb::Vec3 minimum;
                    wb::Vec3 maximum;
                    document.bounds(minimum, maximum);
                    const glm::dvec3 center = 0.5 * (minimum + maximum);

                    Camera camera;
                    camera.setViewport(kPreviewWidth, kPreviewHeight);
                    // A little wider than the model's half-diagonal, so the
                    // silhouette breathes inside the card rather than touching
                    // its edges.
                    camera.focus(center,
                                 std::max(0.62 * glm::length(maximum - minimum), 1e-3));

                    renderer.setMesh(&gl, mesh, {}, {}, center);

                    gl.glViewport(0, 0, kPreviewWidth, kPreviewHeight);
                    gl.glClearColor(0.925f, 0.945f, 0.960f, 1.0f);
                    gl.glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
                    gl.glEnable(GL_DEPTH_TEST);
                    gl.glDepthFunc(GL_LEQUAL);
                    gl.glEnable(GL_BLEND);
                    gl.glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE,
                                           GL_ONE_MINUS_SRC_ALPHA);
                    gl.glLineWidth(1.0f);

                    renderer.draw(&gl, camera.viewProjectionRelative(center));
                    gl.glFinish();

                    image = fbo.toImage().convertToFormat(QImage::Format_RGB32);
                    renderer.destroy(&gl);
                }
            }
        }
    }
    context.doneCurrent();
    return image;
}

}  // namespace

QStringList recentProjects()
{
    QSettings settings;
    const QStringList stored = settings.value(QLatin1String(kRecentProjectsKey)).toStringList();

    QStringList existing;
    for (const QString& path : stored) {
        const QString absolute = normalisedPath(path);
        if (absolute.isEmpty() || !QFileInfo::exists(absolute) || existing.contains(absolute))
            continue;
        existing.append(absolute);
    }
    // Forget deleted or duplicate entries once, so the list does not keep
    // growing dead cards.
    if (existing != stored) settings.setValue(QLatin1String(kRecentProjectsKey), existing);
    return existing;
}

void forgetRecentProject(const QString& path)
{
    const QString absolute = normalisedPath(path);
    if (absolute.isEmpty()) return;

    QStringList paths = recentProjects();
    paths.removeAll(absolute);
    QSettings().setValue(QLatin1String(kRecentProjectsKey), paths);

    // The cached picture belongs to the entry, not to the file: a project that
    // is put back in the list is rendered again.
    QFile::remove(previewFile(absolute));
}

void noteRecentProject(const QString& path)
{
    const QFileInfo info(path);
    if (path.isEmpty() || !info.exists() || !info.isFile()) return;

    const QString absolute = info.absoluteFilePath();
    QStringList paths = recentProjects();
    paths.removeAll(absolute);
    paths.prepend(absolute);
    while (paths.size() > kMaxRecentProjects) paths.removeLast();

    QSettings().setValue(QLatin1String(kRecentProjectsKey), paths);
}

QImage projectPreview(const QString& projectPath)
{
    const QFileInfo project(projectPath);
    if (!project.exists() || !project.isFile()) return {};

    const QString cached = previewFile(projectPath);
    const QFileInfo cacheInfo(cached);
    if (cacheInfo.exists() && cacheInfo.lastModified() >= project.lastModified()) {
        const QImage image(cached);
        if (!image.isNull()) return image;
    }

    const QImage rendered = renderPreview(projectPath);
    if (rendered.isNull()) return {};

    const QImage stored = cardShape(rendered);
    if (!stored.isNull() && !stored.save(cached, "PNG"))
        qWarning() << "ProjectLibrary: could not cache a project preview at" << cached;
    return stored;
}

void storeProjectPreview(const QString& projectPath, const QImage& image)
{
    if (projectPath.isEmpty() || image.isNull()) return;

    const QImage stored = cardShape(image);
    if (!stored.isNull()) stored.save(previewFile(projectPath), "PNG");
}
