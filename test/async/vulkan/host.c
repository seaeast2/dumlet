/* Optional Vulkan 1.2 integration test. Only this executable links Vulkan. */
#include "dvm_embed.h"
#include <vulkan/vulkan.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define VK(call) do { VkResult r_ = (call); if (r_ != VK_SUCCESS) { \
    fprintf(stderr,"%s failed: %d\n",#call,r_); exit(1); } } while(0)
enum { N=10000, WORDS=6, MARK=0x54545454 };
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
    unsigned submitted, work, consumed, readback;
    int mock_failure;
} Host;

static void *read_file(const char *path,size_t *bytes) {
    FILE *fp=fopen(path,"rb");
    assert(fp && !fseek(fp,0,SEEK_END));
    *bytes=(size_t)ftell(fp);
    rewind(fp);
    void *data=malloc(*bytes);
    assert(data && fread(data,1,*bytes,fp)==*bytes);
    fclose(fp);
    return data;
}

static void storage(Host *h, Buffer *b, unsigned words) {
    VkBufferCreateInfo info={.sType=VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
        .size=words*4,.usage=VK_BUFFER_USAGE_STORAGE_BUFFER_BIT};
    VK(vkCreateBuffer(h->device,&info,NULL,&b->buffer));
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(h->device,b->buffer,&req);
    VkPhysicalDeviceMemoryProperties props;
    vkGetPhysicalDeviceMemoryProperties(h->physical,&props);
    uint32_t i;
    for(i=0;i<props.memoryTypeCount;++i)
        if ((req.memoryTypeBits & (1u<<i)) &&
            (props.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT)) break;
    assert(i<props.memoryTypeCount);
    b->coherent=props.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    VkMemoryAllocateInfo alloc={.sType=VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
        .allocationSize=req.size,.memoryTypeIndex=i};
    VK(vkAllocateMemory(h->device,&alloc,NULL,&b->mem));
    VK(vkBindBufferMemory(h->device,b->buffer,b->mem,0));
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
    assert(n);
    h->physical=devices[0];
    VkPhysicalDeviceProperties props;
    for(uint32_t i=0;i<n;i++){
        vkGetPhysicalDeviceProperties(devices[i],&props);
        if(props.deviceType==VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) { h->physical=devices[i]; break; }
    }
    vkGetPhysicalDeviceProperties(h->physical,&props);
    assert(props.apiVersion>=VK_API_VERSION_1_2);
    assert(props.limits.maxComputeWorkGroupCount[0]>=(N+63)/64);
    assert(props.limits.maxComputeWorkGroupInvocations>=64 && props.limits.maxComputeWorkGroupSize[0]>=64);
    assert(props.limits.maxStorageBufferRange>=N*WORDS*4 && props.limits.maxPushConstantsSize>=12);
    printf("device=%s api=%u driver=%u\n",props.deviceName,props.apiVersion,props.driverVersion);
    VkQueueFamilyProperties queues[64];
    n=64;
    vkGetPhysicalDeviceQueueFamilyProperties(h->physical,&n,queues);
    while(h->family<n && !(queues[h->family].queueFlags & VK_QUEUE_COMPUTE_BIT)) h->family++;
    assert(h->family<n);
    float priority=1;
    VkDeviceQueueCreateInfo queue={.sType=VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
        .queueFamilyIndex=h->family,.queueCount=1,.pQueuePriorities=&priority};
    VkDeviceCreateInfo device={.sType=VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
        .queueCreateInfoCount=1,.pQueueCreateInfos=&queue};
    VK(vkCreateDevice(h->physical,&device,NULL,&h->device));
    vkGetDeviceQueue(h->device,h->family,0,&h->queue);
    VkDescriptorSetLayoutBinding bindings[3]={0};
    for(unsigned i=0;i<3;++i) {
        storage(h,&h->buffers[i],i==2?N*WORDS:N+2);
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
static void sync_buffers(Host *h,int upload) {
    for(unsigned i=0;i<3;++i) if(!h->buffers[i].coherent) {
        VkMappedMemoryRange r={.sType=VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE,
            .memory=h->buffers[i].mem,.size=VK_WHOLE_SIZE};
        if(upload) VK(vkFlushMappedMemoryRanges(h->device,1,&r));
        else VK(vkInvalidateMappedMemoryRanges(h->device,1,&r));
    }
}
static void reset(Host *h) {
    h->submitted=h->consumed=h->readback=h->work=0;
    for(unsigned i=0;i<N+2;i++) {
        h->buffers[0].data[i]=i*17;
        h->buffers[1].data[i]=MARK;
    }
    memset(h->buffers[2].data,0,N*WORDS*4);
}
static void submit(Host *h,unsigned count,unsigned frame) {
    if(!count) return;
    assert(count<=N);
    sync_buffers(h,1);
    VK(vkResetFences(h->device,1,&h->fence));
    VkCommandBufferBeginInfo begin={.sType=VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    VK(vkBeginCommandBuffer(h->cmd,&begin));
    VkMemoryBarrier barrier={.sType=VK_STRUCTURE_TYPE_MEMORY_BARRIER,
        .srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT|VK_ACCESS_HOST_WRITE_BIT,
        .dstAccessMask=VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT};
    vkCmdPipelineBarrier(h->cmd,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT|VK_PIPELINE_STAGE_HOST_BIT,
                         VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,0,1,&barrier,0,NULL,0,NULL);
    vkCmdBindPipeline(h->cmd,VK_PIPELINE_BIND_POINT_COMPUTE,h->pipeline);
    vkCmdBindDescriptorSets(h->cmd,VK_PIPELINE_BIND_POINT_COMPUTE,h->pipelineLayout,0,1,&h->set,0,NULL);
    unsigned params[]={count,frame,1};
    vkCmdPushConstants(h->cmd,h->pipelineLayout,VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof params,params);
    vkCmdDispatch(h->cmd,(count+63)/64,1,1);
    barrier.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT;
    barrier.dstAccessMask=VK_ACCESS_HOST_READ_BIT;
    vkCmdPipelineBarrier(h->cmd,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_HOST_BIT,
                         0,1,&barrier,0,NULL,0,NULL);
    VK(vkEndCommandBuffer(h->cmd));
    VkSubmitInfo info={.sType=VK_STRUCTURE_TYPE_SUBMIT_INFO,.commandBufferCount=1,.pCommandBuffers=&h->cmd};
    VK(vkQueueSubmit(h->queue,1,&info,h->fence));
    h->submitted++;
}
static int poll_fence(Host *h) {
    VkResult status=vkGetFenceStatus(h->device,h->fence);
    if(status==VK_NOT_READY) return 0;
    if(status!=VK_SUCCESS) return -1;
    sync_buffers(h,0);
    return 1;
}
static void wait_fence(Host *h) {
    VK(vkWaitForFences(h->device,1,&h->fence,VK_TRUE,5000000000ull));
    assert(poll_fence(h)==1);
}
static void check(Host *h,unsigned count,unsigned add) {
    unsigned *out=h->buffers[1].data;
    for(unsigned i=1;i<=count;++i) assert(out[i]==i*17+add);
    assert(out[0]==MARK && out[count+1]==MARK);
}
static void destroy(Host *h) {
    vkDestroyFence(h->device,h->fence,NULL);
    vkDestroyCommandPool(h->device,h->commands,NULL);
    vkDestroyPipeline(h->device,h->pipeline,NULL);
    vkDestroyPipelineLayout(h->device,h->pipelineLayout,NULL);
    vkDestroyDescriptorPool(h->device,h->descriptors,NULL);
    vkDestroyDescriptorSetLayout(h->device,h->layout,NULL);
    for(unsigned i=0;i<3;++i) {
        vkUnmapMemory(h->device,h->buffers[i].mem);
        vkDestroyBuffer(h->device,h->buffers[i].buffer,NULL);
        vkFreeMemory(h->device,h->buffers[i].mem,NULL);
    }
    vkDestroyDevice(h->device,NULL);
    vkDestroyInstance(h->instance,NULL);
}

static dvm_action callback(void *user,int slot,int a,int b,int c,int *result) {
    Host *h=user;
    (void)b; (void)c;
    switch(slot) {
    case 32:
        if(h->mock_failure) return DVM_REJECT;
        assert(a==N);
        submit(h,N,0);
        *result=73;
        break;
    case 33:
        assert(h->submitted && !h->readback && !h->consumed);
        for(unsigned i=0;i<1000;++i) h->work+=i;
        break;
    case 34:
        assert(h->work==499500 && h->readback && !h->consumed);
        check(h,N,1);
        ++h->consumed;
        break;
    default: return DVM_REJECT;
    }
    return DVM_CONTINUE;
}
static void exercise_host(Host *h,const char *path,const char *shader) {
    dvm_binding bindings[]={{"da_submit_increment",32},{"cpuWork",33},{"consumeResult",34}};
    size_t size;
    char *source=read_file(path,&size);
    assert(!dvm_program_load(source,size,bindings+1,2));
    dvm_program *p=dvm_program_load(source,size,bindings,3);
    assert(p);
    free(source);
    reset(h);
    h->mock_failure=1;
    dvm_instance *vm=dvm_instance_create(p,callback,h);
    assert(dvm_tick(vm,0,0,50000,200000)==DVM_ERROR);
    dvm_instance_destroy(vm);
    h->mock_failure=0;
    vm=dvm_instance_create(p,callback,h);
    assert(dvm_tick(vm,0,0,50000,200000)==DVM_FRAME);
    da_token token;
    assert(h->work && !h->consumed && dvm_request_token(vm,73,&token));
    for(unsigned frame=1;;++frame) {
        assert(frame<5000);
        int status=poll_fence(h);
        if(status) {
            h->readback=status>0;
            assert(dvm_post_event(vm,token,status>0,0)==1);
            assert(!dvm_post_event(vm,token,1,0));
            assert(dvm_tick(vm,frame,frame,50000,200000)==DVM_DONE);
            assert(h->consumed==1);
            break;
        }
        assert(dvm_tick(vm,frame,frame,50000,200000)==DVM_FRAME && !h->consumed);
        struct timespec wait={0,1000000};
        nanosleep(&wait,NULL);
    }
    dvm_instance_destroy(vm);
    vm=dvm_instance_create(p,callback,h);
    assert(!dvm_post_event(vm,token,1,0));
    dvm_instance_destroy(vm);
    // Keep both device submissions alive and deliver their completions in
    // reverse order. Each DVM accepts only its own registration token.
    Host second={0};
    init(&second,shader);
    reset(&second);
    reset(h);
    vm=dvm_instance_create(p,callback,h);
    dvm_instance *other=dvm_instance_create(p,callback,&second);
    da_token later;
    assert(dvm_tick(vm,0,0,50000,200000)==DVM_FRAME);
    assert(dvm_tick(other,0,0,50000,200000)==DVM_FRAME);
    assert(dvm_request_token(vm,73,&token) && dvm_request_token(other,73,&later));
    wait_fence(&second);
    second.readback=1;
    assert(!dvm_post_event(vm,later,1,0) && dvm_post_event(other,later,1,0));
    assert(dvm_tick(other,1,1,50000,200000)==DVM_DONE && second.consumed==1);
    assert(dvm_tick(vm,1,1,50000,200000)==DVM_FRAME);
    wait_fence(h);
    h->readback=1;
    assert(dvm_post_event(vm,token,1,0));
    assert(dvm_tick(vm,2,2,50000,200000)==DVM_DONE && h->consumed==1);
    dvm_instance_destroy(other);
    dvm_instance_destroy(vm);
    destroy(&second);

    // Simulate device loss only after real work has drained safely.
    reset(h);
    vm=dvm_instance_create(p,callback,h);
    assert(dvm_tick(vm,0,0,50000,200000)==DVM_FRAME && dvm_request_token(vm,73,&token));
    wait_fence(h);
    assert(dvm_post_event(vm,token,0,0)==-1);
    assert(dvm_tick(vm,1,1,50000,200000)==DVM_ERROR && !h->consumed);
    dvm_instance_destroy(vm);

    reset(h);
    vm=dvm_instance_create(p,callback,h);
    assert(dvm_tick(vm,0,0,50000,200000)==DVM_FRAME && dvm_request_token(vm,73,&token));
    dvm_instance_destroy(vm);
    wait_fence(h);
    vm=dvm_instance_create(p,callback,h);
    assert(!dvm_post_event(vm,token,1,0));
    dvm_instance_destroy(vm);
    puts("reverse delivery, simulated device loss, late completion passed");
    dvm_program_release(p);
    puts("submit -> CPU work -> fence -> readback -> script consumed once");
}
static uint64_t nanos(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC,&t);
    return (uint64_t)t.tv_sec*1000000000+t.tv_nsec;
}
/* One input and one independently computed result per lane. Include a partial
 * workgroup, and make all writes beyond the requested range observable. */
static void vectors(Host *h, const char *path) {
    FILE *f=fopen(path,"r");
    assert(f);
    unsigned count=0, input[N], expected[N];
    while(count<N && fscanf(f,"%u%u",&input[count],&expected[count])==2) ++count;
    assert(count && feof(f));
    fclose(f);
    reset(h);
    memcpy(h->buffers[0].data+1,input,count*sizeof(unsigned));
    submit(h,count,0);
    wait_fence(h);
    for(unsigned i=0;i<count;i++) {
        unsigned actual=h->buffers[1].data[i+1];
        if(actual!=expected[i]) {
            fprintf(stderr,"lane %u input %u returned %u, expected %u\n",i,input[i],actual,expected[i]);
            exit(1);
        }
        assert(h->buffers[0].data[i+1]==input[i]);
    }
    assert(h->buffers[1].data[0]==MARK);
    for(unsigned i=count+1;i<N+2;i++) assert(h->buffers[1].data[i]==MARK);
    printf("vectors %u passed\n",count);
}

int main(int argc,char **argv) {
    assert(argc==3 || (argc==4 && !strcmp(argv[2],"vectors")));
    Host h={0};
    init(&h,argv[1]);
    if(argc==4) {
        vectors(&h,argv[3]);
    } else if(!strcmp(argv[2],"frames")) {
        for(int mixed=0;mixed<=1;++mixed) {
            reset(&h);
            unsigned *state=h.buffers[2].data;
            if(mixed) for(unsigned i=1;i<N;i+=2) state[WORDS*i+2]=1;
            unsigned frames[]={0,0,1,1,2,3,4};
            uint64_t begin=nanos();
            for(unsigned n=0;n<sizeof(frames)/sizeof(*frames);++n) {
                unsigned f=frames[n];
                submit(&h,N,f);
                wait_fence(&h);
                for(unsigned i=0;i<N;++i) {
                    unsigned out=h.buffers[1].data[i+1], *row=state+i*WORDS;
                    if(mixed && i%2) { assert(out==MARK && row[2]==1); continue; }
                    assert(out==(i+1)*17+(f==0?1:f==1?11:111));
                    assert(row[0]==(f?2u:1u) && row[1]==(f?1u:0u) && row[2]==(f>=2));
                    assert(row[3]==0x80000000u && row[4]==i && row[5]==(i+1)*17+(f?11:1));
                }
            }
            printf("mixed=%d bytes=%d seven dispatches + readback/check=%llu ns\n",
                   mixed,WORDS*N*4,(unsigned long long)(nanos()-begin));
        }
    } else {
        unsigned lengths[]={0,1,63,64,65,10000};
        for(unsigned i=0;i<6;++i) {
            unsigned count=lengths[i];
            reset(&h);
            submit(&h,count,0);
            if(count) wait_fence(&h);
            check(&h,count,1);
        }
        puts("0 1 63 64 65 10000 passed");
        exercise_host(&h,argv[2],argv[1]);
    }
    destroy(&h);
}
