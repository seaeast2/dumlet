// Tidal Halo. Vulkan computes every pixel. The OS only presents the result.
#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <io.h>
#include <fcntl.h>
#else
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#endif
#include <vulkan/vulkan.h>

static void require(int valid, const char *message) {
    if (!valid) { fprintf(stderr,"%s\n",message); exit(1); }
}

#define VK(call) do { VkResult r_ = (call); if (r_ != VK_SUCCESS) { \
    fprintf(stderr,"%s failed: %d\n",#call,r_); exit(1); } } while(0)
static unsigned width=1280, height=720;
static unsigned pixels, stride;
static int palette, paused, quit, mouseX, mouseY;
static float viewX, viewY;
static const char title[] = "TIDAL HALO    /    Dumlet + Vulkan     |     1  2  3   palette     Space   pause     Esc   exit";

typedef struct {
    VkBuffer buffer;
    VkDeviceMemory mem;
    unsigned *data;
    int coherent;
} Buffer;
typedef struct {
    VkInstance instance;
    VkPhysicalDevice physical;
    VkDevice device;
    VkQueue queue;
    uint32_t family;
    VkDescriptorSetLayout layout;
    VkDescriptorPool descriptors;
    VkDescriptorSet set;
    VkPipelineLayout pipelineLayout;
    VkPipeline pipeline;
    VkCommandPool commands;
    VkCommandBuffer cmd;
    VkFence fence;
    Buffer buffers[3];
} Host;

static void *read_file(const char *path,size_t *bytes) {
    FILE *fp=fopen(path,"rb");
    require(fp && !fseek(fp,0,SEEK_END), path);
    long size=ftell(fp);
    require(size>0 && size<64*1024*1024, "Invalid shader or layout size");
    *bytes=(size_t)size;
    rewind(fp);
    char *data=calloc(*bytes+1,1);
    require(data && fread(data,1,*bytes,fp)==*bytes, path);
    fclose(fp);
    return data;
}

static void storage(Host *h, Buffer *b, unsigned words, int local) {
    VkBufferCreateInfo info={.sType=VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
        .size=words*4,.usage=VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT};
    VK(vkCreateBuffer(h->device,&info,NULL,&b->buffer));
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(h->device,b->buffer,&req);
    VkPhysicalDeviceMemoryProperties props;
    vkGetPhysicalDeviceMemoryProperties(h->physical,&props);
    uint32_t i=UINT32_MAX;
    VkMemoryPropertyFlags need=local ? VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT : VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT;
    for(uint32_t k=0;k<props.memoryTypeCount;k++) {
        VkMemoryPropertyFlags flags=props.memoryTypes[k].propertyFlags;
        if ((req.memoryTypeBits & (1u<<k)) && (flags & need)) {
            i=k;
            if (local || (flags & VK_MEMORY_PROPERTY_HOST_CACHED_BIT)) break;
        }
    }
    require(i!=UINT32_MAX,"No suitable Vulkan memory type");
    b->coherent=props.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    VkMemoryAllocateInfo alloc={.sType=VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
        .allocationSize=req.size,.memoryTypeIndex=i};
    VK(vkAllocateMemory(h->device,&alloc,NULL,&b->mem));
    VK(vkBindBufferMemory(h->device,b->buffer,b->mem,0));
    if (local) return;
    void *data;
    VK(vkMapMemory(h->device,b->mem,0,VK_WHOLE_SIZE,0,&data));
    b->data=data;
}

static void init(Host *h,const char *file) {
    VkApplicationInfo app={.sType=VK_STRUCTURE_TYPE_APPLICATION_INFO,.apiVersion=VK_API_VERSION_1_2};
    VkInstanceCreateInfo instance={.sType=VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,.pApplicationInfo=&app};
    VK(vkCreateInstance(&instance,NULL,&h->instance));
    VkPhysicalDevice devices[16];
    uint32_t n=16;
    VK(vkEnumeratePhysicalDevices(h->instance,&n,devices));
    require(n,"No Vulkan devices");
    h->physical=devices[0];
    VkPhysicalDeviceProperties props;
    for(uint32_t i=0;i<n;i++){
        vkGetPhysicalDeviceProperties(devices[i],&props);
        if(props.deviceType==VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) { h->physical=devices[i]; break; }
    }
    vkGetPhysicalDeviceProperties(h->physical,&props);
    require(props.apiVersion>=VK_API_VERSION_1_2, "Vulkan 1.2 required");
    require(props.limits.maxComputeWorkGroupCount[0]>=(pixels+63)/64 &&
            props.limits.maxStorageBufferRange>=pixels*stride*4, "Reduce the resolution");
    fprintf(stderr,"Tidal Halo | %s | %ux%u | %u bytes of state per pixel\n",
            props.deviceName,width,height,stride*4);
    VkQueueFamilyProperties queues[64];
    n=64;
    vkGetPhysicalDeviceQueueFamilyProperties(h->physical,&n,queues);
    while(h->family<n && !(queues[h->family].queueFlags & VK_QUEUE_COMPUTE_BIT)) h->family++;
    require(h->family<n,"No compute queue");
    float priority=1;
    VkDeviceQueueCreateInfo queue={.sType=VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
        .queueFamilyIndex=h->family,.queueCount=1,.pQueuePriorities=&priority};
    VkDeviceCreateInfo device={.sType=VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
        .queueCreateInfoCount=1,.pQueueCreateInfos=&queue};
    VK(vkCreateDevice(h->physical,&device,NULL,&h->device));
    vkGetDeviceQueue(h->device,h->family,0,&h->queue);
    VkDescriptorSetLayoutBinding bindings[3]={0};
    for(unsigned i=0;i<3;++i) {
        storage(h,&h->buffers[i],i==2?pixels*stride:pixels,i==2);
        bindings[i]=(VkDescriptorSetLayoutBinding){i,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1,
                                                   VK_SHADER_STAGE_COMPUTE_BIT,NULL};
    }
    VkDescriptorSetLayoutCreateInfo layout={.sType=VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
        .bindingCount=3,.pBindings=bindings};
    VK(vkCreateDescriptorSetLayout(h->device,&layout,NULL,&h->layout));
    VkDescriptorPoolSize size={VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,3};
    VkDescriptorPoolCreateInfo pool={.sType=VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
        .maxSets=1,.poolSizeCount=1,.pPoolSizes=&size};
    VK(vkCreateDescriptorPool(h->device,&pool,NULL,&h->descriptors));
    VkDescriptorSetAllocateInfo alloc={.sType=VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
        .descriptorPool=h->descriptors,.descriptorSetCount=1,.pSetLayouts=&h->layout};
    VK(vkAllocateDescriptorSets(h->device,&alloc,&h->set));
    for(unsigned i=0;i<3;++i) {
        VkDescriptorBufferInfo buf={h->buffers[i].buffer,0,VK_WHOLE_SIZE};
        VkWriteDescriptorSet write={.sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,.dstSet=h->set,
            .dstBinding=i,.descriptorCount=1,.descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,.pBufferInfo=&buf};
        vkUpdateDescriptorSets(h->device,1,&write,0,NULL);
    }
    VkPushConstantRange push={VK_SHADER_STAGE_COMPUTE_BIT,0,12};
    VkPipelineLayoutCreateInfo pl={.sType=VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
        .setLayoutCount=1,.pSetLayouts=&h->layout,.pushConstantRangeCount=1,.pPushConstantRanges=&push};
    VK(vkCreatePipelineLayout(h->device,&pl,NULL,&h->pipelineLayout));
    size_t bytes;
    uint32_t *code=read_file(file,&bytes);
    require(bytes>=20 && bytes%4==0 && code[0]==0x07230203,"Expected SPIR-V binary");
    VkShaderModule shader;
    VkShaderModuleCreateInfo sm={.sType=VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,.codeSize=bytes,.pCode=code};
    VK(vkCreateShaderModule(h->device,&sm,NULL,&shader));
    free(code);
    VkComputePipelineCreateInfo pipeline={.sType=VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,
        .stage={.sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
                .stage=VK_SHADER_STAGE_COMPUTE_BIT,.module=shader,.pName="main"},.layout=h->pipelineLayout};
    VK(vkCreateComputePipelines(h->device,VK_NULL_HANDLE,1,&pipeline,NULL,&h->pipeline));
    vkDestroyShaderModule(h->device,shader,NULL);
    VkCommandPoolCreateInfo commands={.sType=VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
        .flags=VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT,.queueFamilyIndex=h->family};
    VK(vkCreateCommandPool(h->device,&commands,NULL,&h->commands));
    VkCommandBufferAllocateInfo buf={.sType=VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
        .commandPool=h->commands,.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY,.commandBufferCount=1};
    VK(vkAllocateCommandBuffers(h->device,&buf,&h->cmd));
    VkFenceCreateInfo fence={.sType=VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    VK(vkCreateFence(h->device,&fence,NULL,&h->fence));
}
static void sync_buffer(Host *h, int upload) {
    Buffer *b=&h->buffers[upload ? 0 : 1];
    if (!b->coherent) {
        VkMappedMemoryRange range={.sType=VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE,
            .memory=b->mem,.size=VK_WHOLE_SIZE};
        if(upload) VK(vkFlushMappedMemoryRanges(h->device,1,&range));
        else VK(vkInvalidateMappedMemoryRanges(h->device,1,&range));
    }
}

// A single dispatch advances one coroutine per pixel. Keep binding 2 on
// device across frames. Binding 1 is also the display's packed BGRx image.
static void render(Host *h, unsigned frame, unsigned ms) {
    unsigned input[]={width,height,ms,(unsigned)palette,(unsigned)viewX,(unsigned)viewY};
    memcpy(h->buffers[0].data,input,sizeof input);
    sync_buffer(h,1);
    const unsigned count=pixels;
    VK(vkResetFences(h->device,1,&h->fence));
    VkCommandBufferBeginInfo begin={.sType=VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    VK(vkBeginCommandBuffer(h->cmd,&begin));
    if(frame==0) vkCmdFillBuffer(h->cmd,h->buffers[2].buffer,0,VK_WHOLE_SIZE,0);
    VkMemoryBarrier barrier={.sType=VK_STRUCTURE_TYPE_MEMORY_BARRIER,
        .srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT|VK_ACCESS_SHADER_WRITE_BIT|VK_ACCESS_HOST_WRITE_BIT,
        .dstAccessMask=VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT};
    vkCmdPipelineBarrier(h->cmd,VK_PIPELINE_STAGE_TRANSFER_BIT|VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT|VK_PIPELINE_STAGE_HOST_BIT,
                         VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,0,1,&barrier,0,NULL,0,NULL);
    vkCmdBindPipeline(h->cmd,VK_PIPELINE_BIND_POINT_COMPUTE,h->pipeline);
    vkCmdBindDescriptorSets(h->cmd,VK_PIPELINE_BIND_POINT_COMPUTE,h->pipelineLayout,0,1,&h->set,0,NULL);
    unsigned params[]={count,frame,0};
    vkCmdPushConstants(h->cmd,h->pipelineLayout,VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof params,params);
    vkCmdDispatch(h->cmd,(count+63)/64,1,1);
    barrier.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT;
    barrier.dstAccessMask=VK_ACCESS_HOST_READ_BIT;
    vkCmdPipelineBarrier(h->cmd,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_HOST_BIT,
                         0,1,&barrier,0,NULL,0,NULL);
    VK(vkEndCommandBuffer(h->cmd));
    VkSubmitInfo info={.sType=VK_STRUCTURE_TYPE_SUBMIT_INFO,.commandBufferCount=1,.pCommandBuffers=&h->cmd};
    VK(vkQueueSubmit(h->queue,1,&info,h->fence));
    VK(vkWaitForFences(h->device,1,&h->fence,VK_TRUE,10000000000ull));
    sync_buffer(h,0);
}

static void destroy(Host *h) {
    vkDestroyFence(h->device,h->fence,NULL);
    vkDestroyCommandPool(h->device,h->commands,NULL);
    vkDestroyPipeline(h->device,h->pipeline,NULL);
    vkDestroyPipelineLayout(h->device,h->pipelineLayout,NULL);
    vkDestroyDescriptorPool(h->device,h->descriptors,NULL);
    vkDestroyDescriptorSetLayout(h->device,h->layout,NULL);
    for(unsigned i=0;i<3;++i) {
        if(h->buffers[i].data) vkUnmapMemory(h->device,h->buffers[i].mem);
        vkDestroyBuffer(h->device,h->buffers[i].buffer,NULL);
        vkFreeMemory(h->device,h->buffers[i].mem,NULL);
    }
    vkDestroyDevice(h->device,NULL);
    vkDestroyInstance(h->instance,NULL);
}

static void key(int k) {
    if(k=='q' || k=='Q' || k==27) quit=1;
    if(k==' ') paused=!paused;
    if(k>='1' && k<='3') palette=k-'1';
}
#ifdef _WIN32
static HWND window;
static BITMAPINFO bmp;
static LRESULT CALLBACK messages(HWND w,UINT msg,WPARAM param,LPARAM data) {
    switch(msg) {
        case WM_CLOSE: quit=1; return 0;
        case WM_KEYDOWN: if(!(data & (1u<<30))) key((int)param); return 0;
        case WM_MOUSEMOVE: mouseX=LOWORD(data); mouseY=HIWORD(data); return 0;
    }
    return DefWindowProcA(w,msg,param,data);
}
static void open_window(void) {
    WNDCLASSA wc={.lpfnWndProc=messages,.hInstance=GetModuleHandle(NULL),
                  .hCursor=LoadCursor(NULL,IDC_ARROW),.lpszClassName="DumletHalo"};
    require(RegisterClassA(&wc)!=0,"RegisterClass");
    DWORD style=WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX;
    RECT rect={0,0,(LONG)width,(LONG)height};
    AdjustWindowRect(&rect,style,FALSE);
    window=CreateWindowA(wc.lpszClassName,title,style|WS_VISIBLE,CW_USEDEFAULT,CW_USEDEFAULT,
                         rect.right-rect.left,rect.bottom-rect.top,NULL,NULL,wc.hInstance,NULL);
    require(window!=NULL,"CreateWindow");
    bmp.bmiHeader=(BITMAPINFOHEADER){.biSize=sizeof(BITMAPINFOHEADER),.biWidth=(LONG)width,
        .biHeight=-(LONG)height,.biPlanes=1,.biBitCount=32,.biCompression=BI_RGB};
}
static void present(unsigned *data) {
    HDC dc=GetDC(window);
    SetDIBitsToDevice(dc,0,0,width,height,0,0,0,height,data,&bmp,DIB_RGB_COLORS);
    ReleaseDC(window,dc);
    MSG msg;
    while(PeekMessageA(&msg,NULL,0,0,PM_REMOVE)) DispatchMessageA(&msg);
}
static void close_window(void) { DestroyWindow(window); }
static uint64_t now(void) { return GetTickCount64(); }
static void wait_ms(unsigned ms) { Sleep(ms); }
#else
static Display *display;
static Window window;
static XImage *image;
static Atom close_message;
static void open_window(void) {
    display=XOpenDisplay(NULL);
    require(display!=NULL,"Cannot open display, use --raw for offscreen rendering");
    int s=DefaultScreen(display);
    window=XCreateSimpleWindow(display,RootWindow(display,s),
        (DisplayWidth(display,s)-(int)width)/2,(DisplayHeight(display,s)-(int)height)/2,
        width,height,0,0,0);
    XStoreName(display,window,title);
    XSizeHints hints={.flags=PMinSize|PMaxSize,.min_width=width,.min_height=height,
                      .max_width=width,.max_height=height};
    XSetWMNormalHints(display,window,&hints);
    close_message=XInternAtom(display,"WM_DELETE_WINDOW",False);
    XSetWMProtocols(display,window,&close_message,1);
    XSelectInput(display,window,KeyPressMask|PointerMotionMask);
    image=XCreateImage(display,DefaultVisual(display,s),DefaultDepth(display,s),ZPixmap,
                       0,NULL,width,height,32,(int)width*4);
    require(image && image->bits_per_pixel==32 && image->red_mask==0xff0000,"Need a BGRx display");
    XMapWindow(display,window);
}
static void present(unsigned *data) {
    image->data=(char*)data;
    XPutImage(display,window,DefaultGC(display,DefaultScreen(display)),image,0,0,0,0,width,height);
    XFlush(display);
    while(XPending(display)) {
        XEvent e;
        XNextEvent(display,&e);
        if(e.type==ClientMessage && (Atom)e.xclient.data.l[0]==close_message) quit=1;
        if(e.type==MotionNotify) { mouseX=e.xmotion.x; mouseY=e.xmotion.y; }
        if(e.type==KeyPress) {
            KeySym k=XLookupKeysym(&e.xkey,0);
            key(k==XK_Escape ? 27 : (int)k);
        }
    }
}
static void close_window(void) {
    image->data=NULL;
    XDestroyImage(image);
    XDestroyWindow(display,window);
    XCloseDisplay(display);
}
static uint64_t now(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC,&t);
    return (uint64_t)t.tv_sec*1000+t.tv_nsec/1000000;
}
static void wait_ms(unsigned ms) {
    struct timespec t={0,ms*1000000L};
    nanosleep(&t,NULL);
}
#endif

static unsigned number(const char *s, unsigned low, unsigned high) {
    char *end;
    unsigned long value=strtoul(s,&end,10);
    require(*s && !*end && value>=low && value<=high,"Invalid numeric argument");
    return (unsigned)value;
}

static unsigned fingerprint(Host *h) {
    unsigned v=2166136261u;
    for(unsigned i=0;i<pixels;i++) v=(v^h->buffers[1].data[i])*16777619u;
    return v;
}

static void check_animation(Host *h) {
    palette=0;
    render(h,0,0);
    unsigned a=fingerprint(h);
    render(h,1,300);
    unsigned b=fingerprint(h);
    require(a!=b,"Time did not change the image");
    palette=1;
    render(h,1,300);
    require(b==fingerprint(h),"A duplicate frame advanced a coroutine");
    render(h,2,300);
    unsigned c=fingerprint(h);
    palette=2;
    render(h,3,300);
    unsigned d=fingerprint(h);
    require(c!=b && d!=c && d!=b,"Palette switch failed");
    viewX=width*0.75f;
    render(h,4,300);
    require(fingerprint(h)!=d,"Parallax failed");
    fprintf(stderr,"Animation, repeated frame, palettes and parallax passed [%08x %08x %08x %08x]\n",a,b,c,d);
}

int main(int argc,char **argv) {
    const char usage[]="viewer shader.spv shader.layout.json [--size W H] [--raw FRAMES | --check] [--ms N] [--palette 1|2|3]";
    require(argc>=3,usage);
    unsigned frames=0, ms=0;
    int check=0;
    for(int i=3;i<argc;i++) {
        if(!strcmp(argv[i],"--size") && i+2<argc) {
            width=number(argv[++i],64,3840);
            height=number(argv[++i],64,2160);
        } else if(!strcmp(argv[i],"--raw") && i+1<argc) frames=number(argv[++i],1,36000);
        else if(!strcmp(argv[i],"--ms") && i+1<argc) ms=number(argv[++i],0,3600000);
        else if(!strcmp(argv[i],"--palette") && i+1<argc) palette=number(argv[++i],1,3)-1;
        else if(!strcmp(argv[i],"--check")) check=1;
        else require(0,usage);
    }
    require(!check || !frames,usage);
    size_t bytes;
    char *layout=read_file(argv[2],&bytes);
    const char *state=strstr(layout,"\"stateWords\":");
    require(state && sscanf(state,"\"stateWords\":%u",&stride)==1 && stride>=3 && stride<=64 &&
            strstr(layout,"\"bindings\":[0,1,2]") && strstr(layout,"\"localSize\":64") &&
            strstr(layout,"\"pushBytes\":12"),"Expected Dumlet @computeFrames layout");
    free(layout);
    pixels=width*height;
    viewX=mouseX=width/2;
    viewY=mouseY=height/2;
    Host host={0};
    init(&host,argv[1]);
    if(check) check_animation(&host);
    else if(frames) {
#ifdef _WIN32
        _setmode(_fileno(stdout),_O_BINARY);
#endif
        for(unsigned i=0;i<frames;i++) {
            render(&host,i,ms+i*1000/30);
            require(fwrite(host.buffers[1].data,4,pixels,stdout)==pixels,"Failed writing BGRx stream");
        }
    } else {
        open_window();
        uint64_t last=now(), report=last;
        unsigned frame=0, renders=0;
        while(!quit) {
            uint64_t start=now();
            if(!paused) {
                uint64_t dt=start-last;
                ms+=dt>100?100:(unsigned)dt;
                viewX+=0.085f*(mouseX-viewX);
                viewY+=0.085f*(mouseY-viewY);
                render(&host,frame++,ms);
                ++renders;
            }
            last=start;
            present(host.buffers[1].data);
            unsigned elapsed=(unsigned)(now()-start);
            unsigned target=paused ? 50 : 17;
            if(elapsed<target) wait_ms(target-elapsed);
            if(last-report>=5000) {
                fprintf(stderr,"frame %u  %.1f fps  palette %d%s\n",frame,
                        1000.0*renders/(last-report),palette+1,paused ? "  paused" : "");
                renders=0;
                report=last;
            }
        }
        close_window();
    }
    destroy(&host);
    return 0;
}
