/*
 * ort-shim-check: creates a TensorRT session the way score 3.9 does
 * (score-addon-onnx OnnxContext.hpp: the model's bytes, through ort-shim's
 * API 27 table, providers options device_id, trt_engine_cache_enable,
 * trt_timing_cache_enable), then says how long it took, the model name
 * ONNX Runtime put in the engines' hash (none: the shim did not find the
 * model's file), and each engine it loaded from the cache or built. From
 * ONNX Runtime's own log, so other programs filling the same cache at the
 * same time do not count.
 *
 *   ort-shim-check [--no-folder] model.onnx
 *   ort-shim-check --cuda model.onnx
 *
 * Both print the provider options as ONNX Runtime holds them after the
 * shim applied score's (and its own).
 * --no-folder: as score's nodes that do not pass the model's path (YOLO,
 * DepthAnything...), so the shim has to find the file in its library dirs.
 * Static input shapes only: a model with free dimensions builds its engine
 * at the first run, which this does not do.
 * --cuda: score's CUDA mode (its keys, use_tf32 included), no TensorRT.
 * Env: ORT_SHIM_LIB (default /usr/lib/ort-shim/libonnxruntime.so.1), and
 * the shim's own (ORT_SHIM_TRT_CACHE, ORT_SHIM_MODEL_DIRS...).
 *
 * Build: gcc -O2 -Wall -I<onnxruntime 1.16 headers> -o ort-shim-check ort-shim-check.c -ldl
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <libgen.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "onnxruntime_c_api.h"

static const OrtApi *api;

static void check(OrtStatus *s, const char *what)
{
  if (s) {
    fprintf(stderr, "%s: %s\n", what, api->GetErrorMessage(s));
    exit(1);
  }
}

static double now(void)
{
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return t.tv_sec + t.tv_nsec / 1e9;
}

static int loaded, built;

/* ONNX Runtime's log, verbose: keep the TensorRT EP's cache lines, the
   model name, and warnings and errors. */
static void ORT_API_CALL log_line(void *p, OrtLoggingLevel level, const char *category,
                                  const char *id, const char *where, const char *msg)
{
  (void)p, (void)category, (void)id, (void)where;
  if (strstr(msg, "[TensorRT EP] DeSerialized") && strstr(msg, ".engine")) {
    loaded++;
    printf("loaded: %s\n", strrchr(msg, '/') ? strrchr(msg, '/') + 1 : msg);
  } else if (strstr(msg, "[TensorRT EP] Serialized") && strstr(msg, ".engine")) {
    built++;
    printf("built:  %s\n", strrchr(msg, '/') ? strrchr(msg, '/') + 1 : msg);
  } else if (strstr(msg, "[TensorRT EP] Model name is") || strstr(msg, "[TensorRT EP] Model path is empty")) {
    printf("%s\n", msg);
  } else if (level >= ORT_LOGGING_LEVEL_ERROR) {
    fprintf(stderr, "%s\n", msg);
  }
}

int main(int argc, char **argv)
{
  int folder = 1, cuda = 0;
  if (argc > 1 && !strcmp(argv[1], "--no-folder")) {
    folder = 0;
    argc--, argv++;
  } else if (argc > 1 && !strcmp(argv[1], "--cuda")) {
    cuda = 1;
    argc--, argv++;
  }
  if (argc != 2) {
    fprintf(stderr, "usage: ort-shim-check [--no-folder|--cuda] model.onnx\n");
    return 2;
  }
  const char *model = argv[1];

  const char *lib = getenv("ORT_SHIM_LIB");
  void *h = dlopen(lib && *lib ? lib : "/usr/lib/ort-shim/libonnxruntime.so.1", RTLD_NOW);
  if (!h) {
    fprintf(stderr, "%s\n", dlerror());
    return 1;
  }
  const OrtApiBase *(*get_base)(void) = (const OrtApiBase *(*)(void))dlsym(h, "OrtGetApiBase");
  if (!get_base || !(api = get_base()->GetApi(27))) {
    fprintf(stderr, "no API 27 (is this ort-shim?)\n");
    return 1;
  }

  FILE *f = fopen(model, "rb");
  if (!f) {
    perror(model);
    return 1;
  }
  fseek(f, 0, SEEK_END);
  long len = ftell(f);
  fseek(f, 0, SEEK_SET);
  char *bytes = malloc(len);
  if (fread(bytes, 1, len, f) != (size_t)len) {
    perror(model);
    return 1;
  }
  fclose(f);

  OrtEnv *env;
  OrtSessionOptions *so;
  OrtTensorRTProviderOptionsV2 *trt;
  OrtSession *session;
  check(api->CreateEnvWithCustomLogger(log_line, NULL, ORT_LOGGING_LEVEL_VERBOSE, "ort-shim-check", &env),
        "CreateEnvWithCustomLogger");
  check(api->CreateSessionOptions(&so), "CreateSessionOptions");
  check(api->SetIntraOpNumThreads(so, 1), "SetIntraOpNumThreads");
  check(api->SetInterOpNumThreads(so, 1), "SetInterOpNumThreads");
  check(api->SetSessionGraphOptimizationLevel(so, ORT_ENABLE_ALL), "SetSessionGraphOptimizationLevel");
  if (folder) {
    char *copy = strdup(model);
    check(api->AddSessionConfigEntry(so, "session.model_external_initializers_file_folder_path", dirname(copy)),
          "AddSessionConfigEntry");
    free(copy);
  }
  OrtAllocator *alloc;
  char *text;
  check(api->GetAllocatorWithDefaultOptions(&alloc), "GetAllocatorWithDefaultOptions");
  if (cuda) {
    const char *k[] = {"device_id", "arena_extend_strategy", "cudnn_conv_algo_search",
                       "do_copy_in_default_stream", "cudnn_conv_use_max_workspace", "cudnn_conv1d_pad_to_nc1d",
                       "enable_cuda_graph", "enable_skip_layer_norm_strict_mode", "use_tf32"};
    const char *v[] = {"0", "kNextPowerOfTwo", "EXHAUSTIVE", "1", "1", "1", "0", "1", "0"};
    OrtCUDAProviderOptionsV2 *c;
    check(api->CreateCUDAProviderOptions(&c), "CreateCUDAProviderOptions");
    check(api->UpdateCUDAProviderOptions(c, k, v, 9), "UpdateCUDAProviderOptions");
    check(api->GetCUDAProviderOptionsAsString(c, alloc, &text), "GetCUDAProviderOptionsAsString");
    printf("CUDA options: %s\n", text);
    check(api->SessionOptionsAppendExecutionProvider_CUDA_V2(so, c), "AppendCUDA");
    api->ReleaseCUDAProviderOptions(c);
    trt = NULL;
  } else {
    const char *k[] = {"device_id", "trt_engine_cache_enable", "trt_timing_cache_enable"};
    const char *v[] = {"0", "1", "1"};
    check(api->CreateTensorRTProviderOptions(&trt), "CreateTensorRTProviderOptions");
    check(api->UpdateTensorRTProviderOptions(trt, k, v, 3), "UpdateTensorRTProviderOptions");
    check(api->GetTensorRTProviderOptionsAsString(trt, alloc, &text), "GetTensorRTProviderOptionsAsString");
    printf("TensorRT options: %s\n", text);
    check(api->SessionOptionsAppendExecutionProvider_TensorRT_V2(so, trt), "AppendTensorRT");
  }
  alloc->Free(alloc, text);

  double t0 = now();
  check(api->CreateSessionFromArray(env, bytes, len, so, &session), "CreateSessionFromArray");
  printf("session: %.1f s, %d engine(s) loaded from the cache, %d built\n", now() - t0, loaded, built);
  api->ReleaseSession(session);
  if (trt)
    api->ReleaseTensorRTProviderOptions(trt);
  api->ReleaseSessionOptions(so);
  api->ReleaseEnv(env);
  return 0;
}
