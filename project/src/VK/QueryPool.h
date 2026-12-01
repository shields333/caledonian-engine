#pragma once

#include "vk_types.h"

class CommandBuffer;

class QueryPool
{
public:
	QueryPool(uint32_t count, VkQueryType type, VkQueryPipelineStatisticFlags pipelineStatistics = 0);
	~QueryPool();

	QueryPool(QueryPool&& other) noexcept;
	QueryPool& operator=(QueryPool&& other) noexcept;

	uint32_t writeTimestamp(CommandBuffer& cmd, VkPipelineStageFlagBits2 stage);

	VkResult getResults(std::vector<uint64_t>& results);
	// resets the pool
	void resetPool();

private:

	uint32_t	m_currentQuery = 0;
	uint32_t	m_maxQueries = 0;
	
	VkQueryPool				m_handle = VK_NULL_HANDLE;
};
