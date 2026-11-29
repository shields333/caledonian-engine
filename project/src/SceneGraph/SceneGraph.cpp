#include "SceneGraph.h"

#include <iostream>

#include "vk_mem_alloc.h"

#include "VK/vk_engine.h"
#include "VK/vk_initializers.h"
#include "VK/vk_types.h"
#include "VK/Mesh.h"
#include "VK/ComputePipeline.h"

#include <glm/gtx/quaternion.hpp>

void MeshNode::Draw(const glm::mat4& topMatrix, DrawContext& ctx)
{
    glm::mat4 nodeMatrix = topMatrix * worldTransform;

    for (auto& s : mesh->getSurfaces()) {
        RenderObject def;
        def.drawCmd = s.indirectCommand;
        def.material = reinterpret_cast<MaterialInstance*>(s.material.get());
        def.bounds = s.bounds;
        def.transform = nodeMatrix;

        if (s.material->passType == MaterialPass::Transparent)
            ctx.transparentSurfaces.push_back(def);
        else if (s.material->passType == MaterialPass::Cutout)
            ctx.cutoutSurfaces.push_back(def);
        else
            ctx.opaqueSurfaces.push_back(def);
    }

    // recurse down
    Node::Draw(topMatrix, ctx);
}

void SceneGraph::createPipelines()
{
    m_metalRoughMaterial.build_pipelines();

    m_gpuSceneDataDescriptorLayout = m_metalRoughMaterial.opaquePipeline->getDescriptorLayout(0);
    m_textureLayout = m_metalRoughMaterial.opaquePipeline->getDescriptorLayout(1);
}

void SceneGraph::createBuffers(std::span<uint32_t> indices, std::span<Vertex> vertices)
{
    m_textureSet = m_descriptorPool.allocate(m_textureLayout);

    //write the texture array to its descriptor set
    DescriptorWriter writer;
    writer.writeImageArray(0, images, VulkanEngine::get().m_defaultSamplerLinear->getHandle(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER);
    writer.update_set(VulkanEngine::getDevice()->getHandle(), m_textureSet);

    // shouldn't overwrite an existing mesh
    assert(!m_indexBuffer);

    const size_t vertexBufferSize = vertices.size() * sizeof(Vertex);
    const size_t indexBufferSize = indices.size() * sizeof(uint32_t);

    //create vertex buffer
    m_vertexBuffer = std::make_shared<Buffer>(vertexBufferSize, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT,
        VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE);

    //create index buffer
    m_indexBuffer = std::make_shared<Buffer>(indexBufferSize, VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
        VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE);

    Buffer staging(vertexBufferSize + indexBufferSize, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, VMA_MEMORY_USAGE_CPU_ONLY);

    void* data;
    vmaMapMemory(VulkanEngine::get().m_allocator, staging.getAlloacation(), &data);

    // copy vertex buffer
    memcpy(data, vertices.data(), vertexBufferSize);
    // copy index buffer
    memcpy((char*)data + vertexBufferSize, indices.data(), indexBufferSize);

    VulkanEngine::get().immediateSubmit([&](VkCommandBuffer cmd) {
        VkBufferCopy vertexCopy{ 0 };
        vertexCopy.dstOffset = 0;
        vertexCopy.srcOffset = 0;
        vertexCopy.size = vertexBufferSize;

        vkCmdCopyBuffer(cmd, staging.getHandle(), m_vertexBuffer->getHandle(), 1, &vertexCopy);

        VkBufferCopy indexCopy{ 0 };
        indexCopy.dstOffset = 0;
        indexCopy.srcOffset = vertexBufferSize;
        indexCopy.size = indexBufferSize;

        vkCmdCopyBuffer(cmd, staging.getHandle(), m_indexBuffer->getHandle(), 1, &indexCopy);
        });

    vmaUnmapMemory(VulkanEngine::get().m_allocator, staging.getAlloacation());

    for (auto& mesh : meshes)
        mesh.second->setBuffers(m_vertexBuffer, m_indexBuffer);
    
}

void SceneGraph::updateContext(const glm::mat4& topMatrix)
{
    m_drawContext.opaqueSurfaces.clear();
    m_drawContext.cutoutSurfaces.clear();
    m_drawContext.transparentSurfaces.clear();
    m_opaqueDraws.clear();

    // create renderables from the scenenodes
    for (auto& n : topNodes) {
        n->Draw(topMatrix, m_drawContext);
    }
}

void SceneGraph::cull(CommandBuffer& cmd, FrameData& currentFrame, modules::Culling& cullModule, uint32_t pass)
{
    modules::Culling::CullPushConstants pushConstants;
    pushConstants.frustums = VulkanEngine::get().m_mainCamera.m_frustumPlanes;
    pushConstants.objCount = m_objectCount;
    pushConstants.cull = pass;
    pushConstants.inInstanceBuf = m_instanceBuffer->getAddress();
    pushConstants.inTransformBuf = m_transformBuffer->getAddress();
    pushConstants.inSurfaceBuf = m_surfaceBuffer->getAddress();
    pushConstants.outObjBuf = currentFrame.m_objectDataBuffer->getAddress();
    pushConstants.outDrawCountBuf = currentFrame.m_drawsBuffer->getAddress();
    pushConstants.outDrawBuf = currentFrame.m_drawsBuffer->getAddress() + sizeof(uint32_t)*3;

    cullModule.execute(cmd, currentFrame, pushConstants);
}

void SceneGraph::draw(CommandBuffer& cmd, VkDescriptorSet globalDescriptor, glm::mat4 frustum, Buffer& objectDataBuffer, Buffer& drawsBuffer)
{
    cmd.bindIndexBuffer(*m_indexBuffer);

    size_t opaqueDrawSize = m_drawContext.opaqueSurfaces.size() * sizeof(VkDrawIndexedIndirectCommand);
    size_t opaqueObjSize = m_drawContext.opaqueSurfaces.size() * sizeof(ObjectData);

    size_t cutoutDrawSize = m_drawContext.cutoutSurfaces.size() * sizeof(VkDrawIndexedIndirectCommand);
    size_t cutoutObjSize = m_drawContext.cutoutSurfaces.size() * sizeof(ObjectData);

    auto drawIndirect = [&](const RenderObject& draw, VkDeviceSize drawOffset, uint32_t drawCount, VkDeviceSize countOffset, VkDeviceAddress objectDataAddress) {
        // bind mesh pipeline
        cmd.bindPipeline(draw.material->pipeline->getHandle(), VK_PIPELINE_BIND_POINT_GRAPHICS);

        // bind descriptor sets
        std::vector<VkDescriptorSet> sets = { globalDescriptor, m_textureSet };
        cmd.bindDescriptorSets(sets, draw.material->pipeline->getLayout(), VK_PIPELINE_BIND_POINT_GRAPHICS);

        Mesh::GPUDrawPushConstants pushConstants;
        pushConstants.vertexBufferAddress = m_vertexBuffer->getAddress();
        pushConstants.objectBufferAddress = objectDataAddress;
        pushConstants.materialBufferAddress = m_materialDataBuffer->getAddress();
        cmd.pushConstants(&pushConstants, sizeof(Mesh::GPUDrawPushConstants), draw.material->pipeline->getLayout(), VkShaderStageFlagBits(VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT));

        cmd.drawIndirectCount(drawsBuffer, drawOffset, drawCount, sizeof(VkDrawIndexedIndirectCommand), drawsBuffer, countOffset);
        };

    if (!m_drawContext.opaqueSurfaces.empty())
        drawIndirect(m_drawContext.opaqueSurfaces[0], sizeof(uint32_t)*3, m_drawContext.opaqueSurfaces.size(), 0, objectDataBuffer.getAddress());

    if (!m_drawContext.cutoutSurfaces.empty())
        drawIndirect(m_drawContext.cutoutSurfaces[0], sizeof(uint32_t)*3 + opaqueDrawSize, m_drawContext.cutoutSurfaces.size(), sizeof(uint32_t), objectDataBuffer.getAddress() + opaqueObjSize);

    if (!m_drawContext.transparentSurfaces.empty())
        drawIndirect(m_drawContext.transparentSurfaces[0], sizeof(uint32_t)*3 + opaqueDrawSize + cutoutDrawSize, m_drawContext.transparentSurfaces.size(), sizeof(uint32_t)*2, objectDataBuffer.getAddress() + opaqueObjSize + cutoutObjSize);
}

void SceneGraph::clearAll()
{
    m_descriptorPool.destroy_pools(VulkanEngine::getDevice()->getHandle());
    m_materialDataBuffer.reset();

    m_metalRoughMaterial.clear_resources();

    meshes.clear();
    nodes.clear();
    images.clear();
    materials.clear();

    topNodes.clear();
    samplers.clear();
}