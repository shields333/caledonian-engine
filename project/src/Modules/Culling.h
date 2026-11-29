#pragma once

#include "VK/vk_types.h"

#include "VK/ComputePipeline.h"
#include "VK/Image.h"
#include "Camera.h"

class CommandBuffer;
class FrameData;

namespace modules 
{
	class Culling
	{
	public:
		Culling();
		~Culling();

		Culling(const Culling& other) = delete;
		Culling operator=(const Culling& other) = delete;

		Culling(Culling&& other) noexcept;
		Culling* operator=(Culling&& other) noexcept;

		struct CullPushConstants {
			std::array<Camera::FrustumPlane, 6> frustums;
			uint32_t		objCount;
			uint32_t		cull;
			VkDeviceAddress inInstanceBuf;
			VkDeviceAddress inTransformBuf;
			VkDeviceAddress inSurfaceBuf;
			VkDeviceAddress outObjBuf;
			VkDeviceAddress outDrawCountBuf;
			VkDeviceAddress outDrawBuf;
		};

		struct ResetCounterConstants {
			VkDeviceAddress outDrawCountBuf;
			uint32_t numOfCounters;
		};

		VkDescriptorSetLayout getDescriptorLayout() const { return m_cullPipeline->getDescriptorLayout(0); }
		VkExtent2D getHizExtents() const { return m_hizImage->getExtent2D(); }

		void createHizTexture(VkExtent2D srcExtents, VkSampler sampler);

		void executeHiz(CommandBuffer& cmd, FrameData& currentFrame, Image* srcImg);
		void execute(CommandBuffer& cmd, FrameData& currentFrame, CullPushConstants& constants);

	private:

		std::unique_ptr<ComputePipeline> m_cullPipeline;
		std::unique_ptr<ComputePipeline> m_resetPipeline;

		std::unique_ptr<Image> m_hizImage;
	};

}