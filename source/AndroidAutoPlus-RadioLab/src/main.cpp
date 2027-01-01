/* main.cpp - AAProdigy for the head unit, started by QtArbiter when the tile is opened.
 *
 * It registers with the unit under the ID on its command line (args.h), shows qml\\main.qml with the unit's own Qt 5.1, answers
 * the HMI (shell.cpp), and runs everything else on threads of its own. The start-up is Homebrew's (SPAppstore), which runs on a car. */
#include "view.h"
#include "args.h"
extern "C" {
#include "cluster.h"
}

void operator delete(void *) noexcept {}                 /* nothing here is ever freed */
void operator delete(void *, unsigned int) noexcept {}

wchar_t g_base[260];

static QString qs(const wchar_t *s) { return QString::fromWCharArray((const ushort_t *)s, (int)ihu_wcslen(s)); }
static void on_qt_message(QtMsgType type, const QMessageLogContext &, const QString &text) { LOG("[qt %d] %S", (int)type, (const wchar_t *)text.utf16()); }

extern "C" int ihu_main(void)
{
  static prog_args args;
  static wchar_t data[300];
  wchar_t dir[260], path[320], qdir[300];
  int n = (int)GetModuleFileNameW(0, dir, 260);
  while (n > 0 && dir[n - 1] != L'\\') n--;
  dir[n] = 0;                                              /* ...0x000000DA/app/ */
  int b = n - 1;
  while (b > 0 && dir[b - 1] != L'\\') b--;
  for (int i = 0; i < b; i++) g_base[i] = dir[i];
  wsprintfW(path, L"%sdata", g_base);
  CreateDirectoryW(path, 0);
  wsprintfW(data, L"%sdata\\", g_base);
  g_data = data;
  static wchar_t appbuf[300]; wsprintfW(appbuf, L"%s", dir); g_app = appbuf;   /* ...0x000000DA\app\ : holds the built-in certificate */
  log_start(L"view");
  args_get(&args);
  LOG("[view] AAProdigy " APP_VERSION " in %S, %d arguments: %S; ihu_main at %x", dir, args.argc - 1, ihu_cmdline ? ihu_cmdline : L"(none)", (unsigned)ihu_main);
  settings_load();
  video_check();
  plane_check();
  log_run();

  wsprintfW(qdir, L"%sqml", dir);
  wsprintfW(path, L"%s\\main.qml", qdir);

  /* Qt objects live for the whole process: allocated generously, never freed */
  qInstallMessageHandler(on_qt_message);
  new (ihu_alloc(1024)) QGuiApplication(args.argc, args.argv, 0x050100);
  QQuickView *view = new (ihu_alloc(1024)) QQuickView(0);
  LOG("[view] Qt is up");
  view->setResizeMode(QQuickView::SizeRootObjectToView);
  {                                                        /* the whole screen, see-through, as the unit composes apps */
    QSurfaceFormat f = view->window()->requestedFormat();
    f.setSamples(8);                                       /* as in Homebrew and Doom, whose windows are known to come up */
    view->window()->setFormat(f);
    view->window()->resize(768, 1024);
    view->quickWindow()->setColor(QColor(Qt::transparent));
    view->quickWindow()->setClearBeforeRendering(true);
  }

  session_start();                                         /* before the window: it asks the session what to show */
  AutoShell *shell = shell_start(view);
  permit_start();
  view->setSource(QUrl::fromLocalFile(qs(path)));
  if (!view->rootObject()) {                               /* this unit's Qt lacks something it uses: never just a black tile */
    LOGE("[view] main.qml cannot be loaded (see above): the plain page instead");
    wsprintfW(path, L"%s\\Rescue.qml", qdir);
    view->setSource(QUrl::fromLocalFile(qs(path)));
  }
  shell_qml_loaded(shell);
  plane_repair();
  car_start();
  dim_start();
  sound_start();
  mic_start();
  wheel_start();
  usb_start();
  LOG("[view] entering the event loop");
  int rc = QGuiApplication::exec();
  LOG("[view] exit %d", rc);
  permit_stop();
  usb_end();
  session_bye();
  map_end();
  cluster_end(1000);                                       /* the driver display is given back by the thread that has it */
  video_end(2500);
  Sleep(400);
  log_flush();
  return rc;
}
