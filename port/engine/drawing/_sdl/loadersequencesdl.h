#ifndef OPENBLOOD_PORT_ENGINE_DRAWING__SDL_LOADERSEQUENCESDL_H
#define OPENBLOOD_PORT_ENGINE_DRAWING__SDL_LOADERSEQUENCESDL_H

void LoaderSequenceRegisterSDL();
bool LoaderPrepareWorldSDL();

// During a mission load, run one archive operation on the scene worker.
// The caller pumps the native sequence until the operation is complete.
// Nested reads on the worker and reads outside a load execute inline.
void LoaderDispatchSDL(void (*job)(void *), void *data);

template <typename Job>
void LoaderRunSDL(Job job)
{
    LoaderDispatchSDL([](void *data) { (*static_cast<Job *>(data))(); }, &job);
}

template <typename Read>
auto LoaderReadSDL(Read read) -> decltype(read())
{
    decltype(read()) result;
    LoaderRunSDL([&]() { result = read(); });
    return result;
}

#endif
