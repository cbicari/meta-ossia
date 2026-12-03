/*
 * ort-shim: lets a program built against a newer ONNX Runtime C API (score
 * 3.9 asks for API 27) run on ONNX Runtime 1.16.3 (API 16), the last release
 * with a TensorRT provider for Jetson Xavier (TensorRT 8.5). A stopgap: what
 * a caller needs from a newer API has to be translated here, one entry at a
 * time.
 *
 * - GetApi(v > 16) returns 1.16's function table padded with stubs that
 *   return ORT_NOT_IMPLEMENTED: OrtApi is append-only, so the first entries
 *   line up.
 * - UpdateCUDAProviderOptions: keys 1.16 rejects (use_tf32) are dropped
 *   with a message, the others applied.
 * - UpdateTensorRTProviderOptions: same, plus trt_fp16_enable=1
 *   (ORT_SHIM_TRT_FP16=0 disables) and a persistent engine cache
 *   (ORT_SHIM_TRT_CACHE, default $HOME/.cache/onnxruntime-trt): building an
 *   engine takes minutes on Xavier.
 * - SessionOptionsAppendExecutionProvider_TensorRT_V2: CUDA added behind
 *   TensorRT (ORT_SHIM_TRT_CUDA=0 to leave it alone).
 * - Entries newer than 1.16 that a caller really needs get a translation:
 *   #378 GetTensorData (1.23) -> GetTensorMutableData (score's Pose Detector
 *   reads its outputs with it). The others log "missing API #N Name" when
 *   called (ort-shim-stubs.h, from gen-stubs.py).
 * - CreateSessionFromArray with TensorRT: the session is created from the
 *   model's file instead, when one is found (below "Models given as bytes").
 * Real library: ORT_SHIM_REAL, default ORT_SHIM_DEFAULT_REAL
 * (/usr/lib/libonnxruntime.so.1.16.3, the onnxruntime recipe's).
 *
 * Build: gcc -O2 -Wall -shared -fPIC -pthread -I<onnxruntime 1.16 headers>
 *        -Wl,-soname,libonnxruntime.so.1 -o libonnxruntime.so.1 ort-shim.c -ldl
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <fcntl.h>
#include <ftw.h>
#include <limits.h>
#include <pthread.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "onnxruntime_c_api.h"

#ifndef ORT_SHIM_DEFAULT_REAL
#define ORT_SHIM_DEFAULT_REAL "/usr/lib/libonnxruntime.so.1.16.3"
#endif

#define SLOTS 4096
static const OrtApiBase *real_base;
static const OrtApi *real;
static void *padded[SLOTS];
static OrtApiBase shim_base;

static OrtStatus *missing(int i);
#include "ort-shim-stubs.h"

static OrtStatus *missing(int i)
{
  fprintf(stderr, "[ort-shim] missing API #%d %s (newer than ONNX Runtime 1.16)\n", i, (i >= 0 && i < SHIM_API_ENTRIES) ? shim_names[i] : "?");
  return real->CreateStatus(ORT_NOT_IMPLEMENTED, "not available in ONNX Runtime 1.16 (ort-shim)");
}

static OrtStatus *ORT_API_CALL not_implemented(void) { return missing(-1); }

/*
 * Provider options. In 1.16, UpdateCUDAProviderOptions and
 * UpdateTensorRTProviderOptions set every field of the options: the ones
 * not in the call get their default back (tensorrt_provider_factory.cc,
 * UpdateProviderOptions). And one key 1.16 does not know fails the whole
 * call. So: each key is tried alone on a scratch options object, the ones
 * 1.16 rejects are dropped with a message, and the rest go in one call.
 * (Applying the keys one call each, as this shim did first, kept only the
 * last one: TensorRT ran without fp16 and without its engine cache.)
 */
typedef OrtStatus *(ORT_API_CALL *update_fn)(void *, const char *const *, const char *const *, size_t);
typedef OrtStatus *(ORT_API_CALL *create_fn)(void **);
typedef void(ORT_API_CALL *release_fn)(void *);

#define MAX_KEYS 128

/* caller's keys, then the shim's (which win over the caller's same key) */
static OrtStatus *update_all(const char *what, update_fn update, create_fn create, release_fn release,
                             void *o, const char *const *k, const char *const *v, size_t n,
                             const char *const *sk, const char *const *sv, size_t sn)
{
  const char *keys[MAX_KEYS], *values[MAX_KEYS];
  size_t m = 0;
  void *scratch = NULL;
  OrtStatus *s = create(&scratch);
  if (s) {
    real->ReleaseStatus(s);
    scratch = NULL;
  }
  for (size_t i = 0; i < n + sn && m < MAX_KEYS; i++) {
    const char *key = i < n ? k[i] : sk[i - n], *value = i < n ? v[i] : sv[i - n];
    size_t j;
    for (j = 0; j < m && strcmp(keys[j], key); j++)
      ;
    if (scratch && (s = update(scratch, &key, &value, 1))) {
      fprintf(stderr, "[ort-shim] %s option %s=%s dropped: %s\n", what, key, value, real->GetErrorMessage(s));
      real->ReleaseStatus(s);
      continue;
    }
    keys[j] = key;
    values[j] = value;
    if (j == m)
      m++;
  }
  if (scratch)
    release(scratch);
  return update(o, keys, values, m);
}

static OrtStatus *ORT_API_CALL update_cuda(OrtCUDAProviderOptionsV2 *o, const char *const *k,
                                           const char *const *v, size_t n)
{
  return update_all("CUDA", (update_fn)real->UpdateCUDAProviderOptions,
                    (create_fn)real->CreateCUDAProviderOptions, (release_fn)real->ReleaseCUDAProviderOptions,
                    o, k, v, n, NULL, NULL, 0);
}

static OrtStatus *ORT_API_CALL update_trt(OrtTensorRTProviderOptionsV2 *o, const char *const *k,
                                          const char *const *v, size_t n)
{
  static char def[4096];
  const char *cache = getenv("ORT_SHIM_TRT_CACHE");
  if (!cache || !*cache) {
    const char *home = getenv("HOME");
    snprintf(def, sizeof def, "%s/.cache", home ? home : "/tmp");
    mkdir(def, 0755);
    strncat(def, "/onnxruntime-trt", sizeof def - strlen(def) - 1);
    cache = def;
  }
  mkdir(cache, 0755);
  const char *fp16 = getenv("ORT_SHIM_TRT_FP16");
  const char *ek[] = {"trt_fp16_enable", "trt_engine_cache_enable", "trt_engine_cache_path"};
  const char *ev[] = {(fp16 && !strcmp(fp16, "0")) ? "0" : "1", "1", cache};
  OrtStatus *s = update_all("TensorRT", (update_fn)real->UpdateTensorRTProviderOptions,
                            (create_fn)real->CreateTensorRTProviderOptions,
                            (release_fn)real->ReleaseTensorRTProviderOptions, o, k, v, n, ek, ev, 3);
  if (!s)
    fprintf(stderr, "[ort-shim] TensorRT: fp16=%s, engine cache %s\n", ev[0], cache);
  return s;
}

/* #378 GetTensorData (1.23): read-only view of a tensor's buffer. 1.16 has
   the mutable variant, same buffer. */
static OrtStatus *ORT_API_CALL get_tensor_data(const OrtValue *v, const void **out)
{
  return real->GetTensorMutableData((OrtValue *)v, (void **)out);
}

/*
 * Models given as bytes. score reads a model file and creates the session
 * from its bytes (CreateSessionFromArray). ONNX Runtime 1.16 names a
 * TensorRT engine from a hash of the model's file name, its inputs and its
 * nodes' outputs (TRTGenerateId), the file name only when the session has a
 * path. From bytes:
 * - two models with the same graph and different weights (animeganv2 hayao
 *   and paprika, fast-neural-style candy and mosaic, birefnet general and
 *   portrait...) get the same engine name: the second one runs with the
 *   engine, so the weights, of the first;
 * - engines built ahead with onnxruntime_perf_test, which loads by path, are
 *   not found, and are built again.
 * So, for sessions with the TensorRT provider, the shim looks for the file
 * holding these bytes (same size, same content) and creates the session from
 * it: first in the folder score passes as the external-data folder (score
 * does when it has the path), then under ORT_SHIM_MODEL_DIRS
 * (colon-separated; default $HOME/Documents/ossia, score's library). With no
 * match, the session is created from the bytes, as asked.
 * ORT_SHIM_FROM_ARRAY=1 turns this off.
 */
/* What the shim knows of each live OrtSessionOptions: the providers on it
   and the model folder score gave. */
#define TRACKED 64
#define TRACK_TRT 1
#define TRACK_CUDA 2
static struct {
  const OrtSessionOptions *o;
  int flags;
  char dir[PATH_MAX];
} tracked[TRACKED];
static pthread_mutex_t tracked_lock = PTHREAD_MUTEX_INITIALIZER;

static void track(const OrtSessionOptions *o, int flags, const char *dir)
{
  pthread_mutex_lock(&tracked_lock);
  int i, free_slot = -1;
  for (i = 0; i < TRACKED && tracked[i].o != o; i++)
    if (!tracked[i].o && free_slot < 0)
      free_slot = i;
  if (i == TRACKED && (i = free_slot) >= 0) {
    tracked[i].o = o;
    tracked[i].flags = 0;
    tracked[i].dir[0] = 0;
  }
  if (i >= 0) {
    tracked[i].flags |= flags;
    if (dir)
      snprintf(tracked[i].dir, sizeof tracked[i].dir, "%s", dir);
  }
  pthread_mutex_unlock(&tracked_lock);
}

static int tracked_get(const OrtSessionOptions *o, char *dir)
{
  int flags = 0;
  dir[0] = 0;
  pthread_mutex_lock(&tracked_lock);
  for (int i = 0; i < TRACKED; i++)
    if (tracked[i].o == o) {
      flags = tracked[i].flags;
      memcpy(dir, tracked[i].dir, PATH_MAX);
      break;
    }
  pthread_mutex_unlock(&tracked_lock);
  return flags;
}

static void untrack(const OrtSessionOptions *o)
{
  pthread_mutex_lock(&tracked_lock);
  for (int i = 0; i < TRACKED; i++)
    if (tracked[i].o == o)
      tracked[i].o = NULL;
  pthread_mutex_unlock(&tracked_lock);
}

static OrtStatus *ORT_API_CALL add_config_entry(OrtSessionOptions *o, const char *k, const char *v)
{
  if (k && v && !strcmp(k, "session.model_external_initializers_file_folder_path"))
    track(o, 0, v);
  return real->AddSessionConfigEntry(o, k, v);
}

/* score's TensorRT mode registers TensorRT alone: the nodes TensorRT does
   not take (between the subgraphs it does) then run on the CPU, with copies
   to and from the GPU at each boundary. ONNX Runtime's documentation, and
   onnxruntime_perf_test, put CUDA behind TensorRT, so do the same
   (ORT_SHIM_TRT_CUDA=0 to leave TensorRT alone). */
static OrtStatus *ORT_API_CALL append_trt(OrtSessionOptions *o, const OrtTensorRTProviderOptionsV2 *t)
{
  OrtStatus *s = real->SessionOptionsAppendExecutionProvider_TensorRT_V2(o, t);
  if (s)
    return s;
  char dir[PATH_MAX];
  int had_cuda = tracked_get(o, dir) & TRACK_CUDA;
  track(o, TRACK_TRT, NULL);
  const char *env = getenv("ORT_SHIM_TRT_CUDA");
  if (had_cuda || (env && !strcmp(env, "0")))
    return NULL;
  OrtCUDAProviderOptionsV2 *c = NULL;
  OrtStatus *e = real->CreateCUDAProviderOptions(&c);
  if (!e)
    e = real->SessionOptionsAppendExecutionProvider_CUDA_V2(o, c);
  if (e) {
    fprintf(stderr, "[ort-shim] CUDA behind TensorRT not added: %s\n", real->GetErrorMessage(e));
    real->ReleaseStatus(e);
  } else {
    track(o, TRACK_CUDA, NULL);
    fprintf(stderr, "[ort-shim] CUDA added behind TensorRT, for the nodes TensorRT does not take\n");
  }
  if (c)
    real->ReleaseCUDAProviderOptions(c);
  return NULL;
}

/* A caller adding CUDA itself after TensorRT: already there. */
static OrtStatus *ORT_API_CALL append_cuda_v2(OrtSessionOptions *o, const OrtCUDAProviderOptionsV2 *c)
{
  char dir[PATH_MAX];
  if (tracked_get(o, dir) & TRACK_CUDA)
    return NULL;
  OrtStatus *s = real->SessionOptionsAppendExecutionProvider_CUDA_V2(o, c);
  if (!s)
    track(o, TRACK_CUDA, NULL);
  return s;
}

static OrtStatus *ORT_API_CALL append_cuda(OrtSessionOptions *o, const OrtCUDAProviderOptions *c)
{
  char dir[PATH_MAX];
  if (tracked_get(o, dir) & TRACK_CUDA)
    return NULL;
  OrtStatus *s = real->SessionOptionsAppendExecutionProvider_CUDA(o, c);
  if (!s)
    track(o, TRACK_CUDA, NULL);
  return s;
}

static OrtStatus *ORT_API_CALL clone_options(const OrtSessionOptions *in, OrtSessionOptions **out)
{
  OrtStatus *s = real->CloneSessionOptions(in, out);
  char dir[PATH_MAX];
  int flags = tracked_get(in, dir);
  if (!s && (flags || dir[0]))
    track(*out, flags, dir);
  return s;
}

static void ORT_API_CALL release_options(OrtSessionOptions *o)
{
  untrack(o);
  real->ReleaseSessionOptions(o);
}

/* The search: nftw has no user pointer, hence these, under search_lock. */
static pthread_mutex_t search_lock = PTHREAD_MUTEX_INITIALIZER;
static const char *want_data;
static size_t want_len;
static char found[PATH_MAX];

static int same_content(const char *path)
{
  int fd = open(path, O_RDONLY | O_CLOEXEC);
  if (fd < 0)
    return 0;
  const size_t chunk = 1 << 20;
  char *buf = malloc(chunk);
  size_t off = 0;
  int same = buf != NULL;
  while (same && off < want_len) {
    ssize_t r = read(fd, buf, want_len - off < chunk ? want_len - off : chunk);
    if (r <= 0)
      break;
    same = !memcmp(buf, want_data + off, (size_t)r);
    off += (size_t)r;
  }
  free(buf);
  close(fd);
  return same && off == want_len;
}

/* Among identical files, the first path in byte order, so every machine
   picks the same name. */
static int visit(const char *p, const struct stat *st, int type, struct FTW *f)
{
  if (type == FTW_D && f->level > 0 && !strcmp(p + f->base, ".git"))
    return FTW_SKIP_SUBTREE;
  if (type == FTW_F && (size_t)st->st_size == want_len &&
      (!found[0] || strcmp(p, found) < 0) && same_content(p))
    snprintf(found, sizeof found, "%s", p);
  return FTW_CONTINUE;
}

static int visit_top(const char *p, const struct stat *st, int type, struct FTW *f)
{
  if (type == FTW_D && f->level > 0)
    return FTW_SKIP_SUBTREE;
  return visit(p, st, type, f);
}

static void search(const char *root, int recursive)
{
  char real_root[PATH_MAX];
  if (!root || !*root || !realpath(root, real_root))
    return;
  nftw(real_root, recursive ? visit : visit_top, 16, FTW_PHYS | FTW_ACTIONRETVAL);
}

static int find_model_file(const char *hint_dir, const void *data, size_t len, char *out)
{
  pthread_mutex_lock(&search_lock);
  want_data = data;
  want_len = len;
  found[0] = 0;
  search(hint_dir, 0);
  if (!found[0]) {
    const char *dirs = getenv("ORT_SHIM_MODEL_DIRS");
    char def[PATH_MAX], list[4096];
    if (!dirs || !*dirs) {
      const char *home = getenv("HOME");
      snprintf(def, sizeof def, "%s/Documents/ossia", home ? home : "/root");
      dirs = def;
    }
    snprintf(list, sizeof list, "%s", dirs);
    char *save = NULL;
    for (char *d = strtok_r(list, ":", &save); d; d = strtok_r(NULL, ":", &save))
      search(d, 1);
  }
  int ok = found[0] != 0;
  if (ok)
    memcpy(out, found, PATH_MAX);
  pthread_mutex_unlock(&search_lock);
  return ok;
}

static OrtStatus *ORT_API_CALL session_from_array(const OrtEnv *env, const void *data, size_t len,
                                                  const OrtSessionOptions *o, OrtSession **out)
{
  char dir[PATH_MAX], path[PATH_MAX];
  const char *off = getenv("ORT_SHIM_FROM_ARRAY");
  if ((tracked_get(o, dir) & TRACK_TRT) && !(off && !strcmp(off, "1"))) {
    if (find_model_file(dir, data, len, path)) {
      fprintf(stderr, "[ort-shim] TensorRT session from %s (the file of the model given as bytes)\n", path);
      return real->CreateSession(env, path, o, out);
    }
    fprintf(stderr, "[ort-shim] model given as bytes (%zu bytes) not found under %s or ORT_SHIM_MODEL_DIRS: "
                    "TensorRT engines named without its file name\n", len, dir[0] ? dir : "-");
  }
  return real->CreateSessionFromArray(env, data, len, o, out);
}

static const OrtApi *ORT_API_CALL shim_get_api(uint32_t version) NO_EXCEPTION
{
  if (version <= ORT_API_VERSION)
    return real_base->GetApi(version);
  return (const OrtApi *)padded;
}

static void init(void)
{
  const char *path = getenv("ORT_SHIM_REAL");
  if (!path || !*path)
    path = ORT_SHIM_DEFAULT_REAL;
  void *h = dlopen(path, RTLD_NOW | RTLD_LOCAL);
  if (!h) {
    fprintf(stderr, "[ort-shim] cannot load %s: %s\n", path, dlerror());
    return;
  }
  const OrtApiBase *(*get)(void) = (const OrtApiBase *(*)(void))dlsym(h, "OrtGetApiBase");
  if (!get || !(real_base = get()) || !(real = real_base->GetApi(ORT_API_VERSION))) {
    fprintf(stderr, "[ort-shim] %s has no usable OrtGetApiBase\n", path);
    real_base = NULL;
    return;
  }
  size_t n = sizeof(OrtApi) / sizeof(void *);
  memcpy(padded, real, sizeof(OrtApi));
  for (size_t i = n; i < SLOTS; i++)
    padded[i] = (i < SHIM_API_ENTRIES) ? shim_stubs[i - SHIM_FIRST_MISSING] : (void *)not_implemented;
  padded[offsetof(OrtApi, UpdateCUDAProviderOptions) / sizeof(void *)] = (void *)update_cuda;
  padded[offsetof(OrtApi, UpdateTensorRTProviderOptions) / sizeof(void *)] = (void *)update_trt;
  padded[378] = (void *)get_tensor_data; /* GetTensorData */
#define HOOK(entry, fn) padded[offsetof(OrtApi, entry) / sizeof(void *)] = (void *)(fn)
  HOOK(AddSessionConfigEntry, add_config_entry);
  HOOK(SessionOptionsAppendExecutionProvider_TensorRT_V2, append_trt);
  HOOK(SessionOptionsAppendExecutionProvider_CUDA_V2, append_cuda_v2);
  HOOK(SessionOptionsAppendExecutionProvider_CUDA, append_cuda);
  HOOK(CloneSessionOptions, clone_options);
  HOOK(ReleaseSessionOptions, release_options);
  HOOK(CreateSessionFromArray, session_from_array);
#undef HOOK
  shim_base.GetApi = shim_get_api;
  shim_base.GetVersionString = real_base->GetVersionString;
  fprintf(stderr, "[ort-shim] ONNX Runtime %s from %s (%zu API entries)\n", real_base->GetVersionString(), path, n);
}

__attribute__((visibility("default"))) const OrtApiBase *ORT_API_CALL OrtGetApiBase(void) NO_EXCEPTION
{
  static int done;
  if (!done) {
    init();
    done = 1;
  }
  return real_base ? &shim_base : NULL;
}
