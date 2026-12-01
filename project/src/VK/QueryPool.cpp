#include "QueryPool.h"

#include "vk_engine.h"

QueryPool::QueryPool(uint32_t count, VkQueryType type, VkQueryPipelineStatisticFlags pipelineStatistics /* = 0 */) :
    m_maxQueries(count)
{
    // Create query pool
    VkQueryPoolCreateInfo poolCreateInfo{ VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO };
    poolCreateInfo.queryType = type;
    poolCreateInfo.queryCount = count;
    poolCreateInfo.pipelineStatistics = pipelineStatistics;

    vkCreateQueryPool(VulkanEngine::getDevice()->getHandle(), &poolCreateInfo, nullptr, &m_handle);
    vkResetQueryPool(VulkanEngine::getDevice()->getHandle(), m_handle, 0, count);      // Reset all queries
}

QueryPool::~QueryPool()
{
    vkDestroyQueryPool(VulkanEngine::getDevice()->getHandle(), m_handle, nullptr);
}

QueryPool::QueryPool(QueryPool&& other) noexcept
{
    *this = std::move(other);
}

QueryPool& QueryPool::operator=(QueryPool&& other) noexcept
{
    m_handle = std::exchange(other.m_handle, VK_NULL_HANDLE);

    m_maxQueries = other.m_maxQueries;

    return *this;
}

uint32_t QueryPool::writeTimestamp(CommandBuffer& cmd, VkPipelineStageFlagBits2 stage)
{
    if (m_currentQuery == m_maxQueries) {
        fmt::println(stderr, "Query pool has run out of queries to timestamp!");
        return 0;
    }
    vkCmdWriteTimestamp2(cmd.getHandle(), stage, m_handle, m_currentQuery);

    return m_currentQuery++;
}

VkResult QueryPool::getResults(std::vector<uint64_t>& results)
{
    if (m_currentQuery) {
        results.resize(m_currentQuery);
        return vkGetQueryPoolResults(VulkanEngine::getDevice()->getHandle(), m_handle, 0, m_currentQuery, sizeof(uint64_t) * m_currentQuery, results.data(), sizeof(uint64_t), VK_QUERY_RESULT_64_BIT);
    }

    return VkResult::VK_NOT_READY;
}


void QueryPool::resetPool()
{
    vkResetQueryPool(VulkanEngine::getDevice()->getHandle(), m_handle, 0, m_maxQueries);
    m_currentQuery = 0;
}
