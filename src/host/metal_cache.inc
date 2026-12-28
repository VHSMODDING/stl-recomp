/* Only immutable copies of shader tokens go to worker threads. State,
 * COM records and the render encoder stay on the game thread. */
@interface STLShaderJob : NSOperation {
@public
    NSData *tokens;
    dxso_options options;
    dxso_shader result;
    id<MTLFunction> function;
}
@end

@implementation STLShaderJob
- (void)main {
    @autoreleasepool {
        if (dxso_translate(tokens.bytes, tokens.length / 4, &options, &result)) return;
        NSError *error = nil;
        /* Each translation starts with the same entry name. Give it a
         * stable stage-specific name before combining libraries on disk. */
        uint64_t tag = UINT64_C(14695981039346656037);
        for (const unsigned char *p = (const unsigned char *)result.text; *p; p++)
            tag = (tag ^ *p) * UINT64_C(1099511628211);
        NSString *entry = [NSString stringWithFormat:@"stl_%s_%016llx",
                           result.pixel ? "ps" : "vs", (unsigned long long)tag];
        NSString *source = [[NSString stringWithUTF8String:result.text]
                            stringByReplacingOccurrencesOfString:@"dxso_main" withString:entry];
        id<MTLLibrary> lib = [G->dev newLibraryWithSource:source options:nil error:&error];
        function = [lib newFunctionWithName:entry];
        if (!function) snprintf(result.error, sizeof result.error, "%s",
                                error.localizedDescription.UTF8String ?: "missing dxso_main");
        free(result.text);
        result.text = NULL;
    }
}
@end

static NSOperationQueue *shader_queue;
static NSMutableDictionary<NSData *, STLShaderJob *> *shader_jobs;
static dispatch_queue_t archive_queue;
static NSURL *archive_dir;
static unsigned archive_hits;

static void cache_init(void) {
    shader_jobs = [NSMutableDictionary new];
    if (!getenv("STL_SERIAL_SHADERS")) {
        shader_queue = [NSOperationQueue new];
        shader_queue.name = @"Legacy shader compilation";
        shader_queue.maxConcurrentOperationCount = 3;
        shader_queue.qualityOfService = NSQualityOfServiceUserInitiated;
    }
    if (getenv("STL_NO_ARCHIVE")) return;
    if (@available(macOS 11.0, *)) {
        NSFileManager *fm = NSFileManager.defaultManager;
        NSURL *dir = [[fm URLsForDirectory:NSCachesDirectory inDomains:NSUserDomainMask].firstObject
                      URLByAppendingPathComponent:@"stl-recomp" isDirectory:YES];
        if (!dir || ![fm createDirectoryAtURL:dir withIntermediateDirectories:YES attributes:nil error:nil]) return;
        NSString *name = [NSString stringWithFormat:@"metal-v3-%llu", (unsigned long long)G->dev.registryID];
        NSURL *folder = [dir URLByAppendingPathComponent:name isDirectory:YES];
        if (![fm createDirectoryAtURL:folder withIntermediateDirectories:YES attributes:nil error:nil]) return;
        archive_dir = folder;
        archive_queue = dispatch_queue_create("stl.metal.archive",
            dispatch_queue_attr_make_with_qos_class(DISPATCH_QUEUE_SERIAL, QOS_CLASS_UTILITY, 0));
    }
}

/* A separate archive for each layout keeps one failed compile from
 * invalidating the rest. Metal still checks the descriptor on every hit. */
static NSURL *pipeline_url(MTLRenderPipelineDescriptor *pd, const void *layout, size_t size) {
    if (!archive_dir || ![pd.vertexFunction.name hasPrefix:@"stl_vs_"] ||
        ![pd.fragmentFunction.name hasPrefix:@"stl_ps_"]) return nil;
    uint64_t tag = UINT64_C(14695981039346656037);
    for (size_t i = 0; i < size; i++)
        tag = (tag ^ ((const uint8_t *)layout)[i]) * UINT64_C(1099511628211);
    NSString *name = [NSString stringWithFormat:@"%@-%@-%016llx.bin",
                      pd.vertexFunction.name, pd.fragmentFunction.name, (unsigned long long)tag];
    return [archive_dir URLByAppendingPathComponent:name];
}

static id<MTLRenderPipelineState> load_pipeline(MTLRenderPipelineDescriptor *pd, NSURL *url) {
    if (!url || ![NSFileManager.defaultManager fileExistsAtPath:url.path]) return nil;
    if (@available(macOS 11.0, *)) {
        MTLBinaryArchiveDescriptor *desc = [MTLBinaryArchiveDescriptor new];
        desc.url = url;
        id<MTLBinaryArchive> archive = [G->dev newBinaryArchiveWithDescriptor:desc error:nil];
        if (!archive) return nil;
        pd.binaryArchives = @[archive];
        id<MTLRenderPipelineState> st = [G->dev newRenderPipelineStateWithDescriptor:pd
            options:MTLPipelineOptionFailOnBinaryArchiveMiss reflection:nil error:nil];
        pd.binaryArchives = nil;
        if (st) archive_hits++;
        return st;
    }
    return nil;
}

static void archive_pipeline(MTLRenderPipelineDescriptor *pd, NSURL *url) {
    if (!url) return;
    if (@available(macOS 11.0, *)) {
        MTLRenderPipelineDescriptor *snapshot = [pd copy];
        dispatch_async(archive_queue, ^{
            @autoreleasepool {
                NSError *error = nil;
                id<MTLBinaryArchive> archive = [G->dev newBinaryArchiveWithDescriptor:
                                               [MTLBinaryArchiveDescriptor new] error:&error];
                NSURL *tmp = [archive_dir URLByAppendingPathComponent:NSUUID.UUID.UUIDString];
                if (![archive addRenderPipelineFunctionsWithDescriptor:snapshot error:&error] ||
                    ![archive serializeToURL:tmp error:&error] ||
                    rename(tmp.fileSystemRepresentation, url.fileSystemRepresentation)) {
                    fprintf(stderr, "[metal] archive write failed: %s\n",
                            error.localizedDescription.UTF8String ?: strerror(errno));
                    unlink(tmp.fileSystemRepresentation);
                }
            }
        });
    }
}

/* The default 2D sampler variant is by far the most common. Other variants
 * are compiled only when the game requests them. */
static STLShaderJob *shader_job(blob_t *b, uint32_t key, int prepare) {
    NSMutableData *identity = [NSMutableData dataWithBytes:&key length:sizeof key];
    [identity appendBytes:hle_ptr(b->code) length:b->len];
    STLShaderJob *job = shader_jobs[identity];
    if (!job) {
        job = [STLShaderJob new];
        job->tokens = [NSData dataWithBytes:hle_ptr(b->code) length:b->len];
        for (int s = 0; s < 8; s++) {
            int k = (key >> (2*s)) & 3;
            job->options.sampler_type[s] = k == 1 ? DXSO_TEX_CUBE : k == 2 ? DXSO_TEX_3D : DXSO_TEX_2D;
            if (k == 3) job->options.sampler_depth |= (uint16_t)(1u << s);
        }
        shader_jobs[identity] = job;
        if (prepare) [shader_queue addOperation:job];
        else [job start];
    }
    if (!prepare && !job.finished) {
        job.queuePriority = NSOperationQueuePriorityVeryHigh;
        [job waitUntilFinished];
    }
    return job;
}

void gpu_prepare_shader(uint32_t obj) {
    if (obj && shader_queue) shader_job(OBJ(obj, blob_t), 0, 1);
}
