// Test runner: Catch2 with a QGuiApplication (needed by the PDF engraver's fonts).
#include <QGuiApplication>
#include <catch_amalgamated.hpp>

int main(int argc, char* argv[]) {
    int qargc = 1;
    char* qargv[] = {argv[0], nullptr};
    QGuiApplication app(qargc, qargv);
    return Catch::Session().run(argc, argv);
}
