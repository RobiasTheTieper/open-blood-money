// Keep the desktop entry separate so the headless test executable can link
// the same game and platform objects with its own main on every host.
int OpenBloodMain(int argc, char **argv);
int main(int argc, char **argv)
{
    return OpenBloodMain(argc, argv);
}
