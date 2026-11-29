#include "Culling.h"

#include "VK/vk_engine.h"
#include "VK/CommandPool.h"

namespace modules
{
	Culling::Culling()
	{
		m_cullPipeline = std::make_unique<ComputePipeline>(SHADER_PATH + "culling.comp.spv");
		m_resetPipeline = std::make_unique<ComputePipeline>(SHADER_PATH + "resetDraw.comp.spv");
	}

	Culling::~Culling()
	{
		m_hizImage.reset();

		m_cullPipeline.reset();
		m_resetPipeline.reset();
	}

	Culling::Culling(Culling&& other) noexcept
	{
		*this = std::move(other);
	}

	Culling* Culling::operator=(Culling&& other) noexcept
	{
		m_hizImage = std::move(other.m_hizImage);

		m_cullPipeline = std::move(other.m_cullPipeline);
		m_resetPipeline = std::move(other.m_resetPipeline);

		return this;
	}

	void Culling::createHizTexture(VkExtent2D srcExtents, VkSampler sampler)
	{
		m_hizImage = std::make_unique<Image>(VkFormat::VK_FORMAT_R32_SFLOAT, VkExtent3D{ roundUpToPowerOfTwo(srcExtents.width / 2), roundUpToPowerOfTwo(srcExtents.height / 2), 1 },
			VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_2_STORAGE_BIT_KHR, nullptr, true);
		m_hizImage->setSampler(sampler);
	}

	void Culling::executeHiz(CommandBuffer& cmd, FrameData& currentFrame, Image* srcImg)
	{
		std::vector<VkImageView> mipViews = m_hizImage->getMipMapViews();
		VkDescriptorSet hizDescriptor = currentFrame.m_frameDescriptors.allocate(VulkanEngine::get().m_downSampleModule->getDescriptorLayout());
		DescriptorWriter writer;
		writer.writeImage(0, srcImg->getViewHandle(), VulkanEngine::get().m_samplerMin->getHandle(), VkImageLayout::VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VkDescriptorType::VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER);
		writer.writeImageArray(1, mipViews, VulkanEngine::get().m_samplerMin->getHandle(), VkImageLayout::VK_IMAGE_LAYOUT_GENERAL, VkDescriptorType::VK_DESCRIPTOR_TYPE_STORAGE_IMAGE);
		writer.writeImage(2, mipViews[5], VulkanEngine::get().m_defaultSamplerLinear->getHandle(), VkImageLayout::VK_IMAGE_LAYOUT_GENERAL, VkDescriptorType::VK_DESCRIPTOR_TYPE_STORAGE_IMAGE);
		writer.update_set(VulkanEngine::getDevice()->getHandle(), hizDescriptor);
		VulkanEngine::get().m_downSampleModule->execute(&cmd, srcImg, m_hizImage.get(), hizDescriptor, 0, m_hizImage->getMipCount(), modules::MIN);

		cmd.barrier(*srcImg, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT, VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT);
	}

	void Culling::execute(CommandBuffer& cmd, FrameData& currentFrame, CullPushConstants& constants)
	{
		DescriptorWriter writer;

		VkDescriptorSet cullDescriptor = currentFrame.m_frameDescriptors.allocate(m_cullPipeline->getDescriptorLayout(0));
		writer.write_buffer(0, currentFrame.m_gpuSceneDataBuffer->getHandle(), sizeof(GPUSceneData), 0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER);
		writer.writeImage(1, m_hizImage->getViewHandle(), m_hizImage->getSamplerHandle(), VkImageLayout::VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VkDescriptorType::VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER);
		writer.update_set(VulkanEngine::getDevice()->getHandle(), cullDescriptor);

		cmd.barrier(*m_hizImage, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT, 0, m_hizImage->getMipCount());

		uint32_t* opaqueDrawPtr = (uint32_t*)currentFrame.m_drawsBuffer->getInfo().pMappedData;
		uint32_t* cutoutDrawPtr = (uint32_t*)((char*)opaqueDrawPtr + sizeof(uint32_t));
		uint32_t* transparentDrawPtr = (uint32_t*)((char*)cutoutDrawPtr + sizeof(uint32_t));

		ResetCounterConstants resetConstants;
		resetConstants.outDrawCountBuf = currentFrame.m_drawsBuffer->getAddress();
		resetConstants.numOfCounters = 3; //TODO: query the number of active material pipelines

		if (constants.cull == 1)
			cmd.barrier(*m_hizImage, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT, 0, m_hizImage->getMipCount());

		cmd.bindPipeline(m_resetPipeline->getHandle(), VK_PIPELINE_BIND_POINT_COMPUTE);

		// sizeof returns 16 bytes so manually setting size to 12
		cmd.pushConstants(&resetConstants, 12, m_resetPipeline->getLayout(), VK_SHADER_STAGE_COMPUTE_BIT);
		cmd.dispatch(1, 1, 1);

		cmd.bindPipeline(m_cullPipeline->getHandle(), VK_PIPELINE_BIND_POINT_COMPUTE);

		cmd.bindDescriptorSet(cullDescriptor, m_cullPipeline->getLayout(), VK_PIPELINE_BIND_POINT_COMPUTE);

		cmd.pushConstants(&constants, sizeof(CullPushConstants), m_cullPipeline->getLayout(), VK_SHADER_STAGE_COMPUTE_BIT);

		cmd.barrier(*currentFrame.m_objectDataBuffer, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_WRITE_BIT);
		cmd.barrier(*currentFrame.m_drawsBuffer, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_WRITE_BIT);

		uint32_t groupCount = constants.objCount / 32 + (constants.objCount % 32 ? 1 : 0);
		cmd.dispatch(groupCount, 1, 1);

		cmd.barrier(*currentFrame.m_objectDataBuffer, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT);
		cmd.barrier(*currentFrame.m_drawsBuffer, VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT, VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT);

	}
}