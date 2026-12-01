#include <Profiler.h>

#include "VK/vk_engine.h"

GPUProfiler::GPUProfiler(uint32_t poolCount, float timestampPeriod) :
	m_timeStampPeriod(timestampPeriod)
{
	m_queryPoolStorage.reserve(poolCount);

	for (int i = 0; i < poolCount; i++) {
		m_queryPoolStorage.emplace_back(100, VK_QUERY_TYPE_TIMESTAMP);
	}
}

GPUProfiler::~GPUProfiler()
{
}

void GPUProfiler::beginSession(uint32_t frameID)
{
	m_activeQueryPool = &m_queryPoolStorage[frameID];
}

void GPUProfiler::endSession()
{
	m_activeQueryPool = nullptr;
}

void GPUProfiler::beginProfile(CommandBuffer& cmd, VkPipelineStageFlagBits2 stage, float* key)
{
	if (m_activeQueryPool) {
		uint32_t queryNum = m_activeQueryPool->queryPool.writeTimestamp(cmd, stage);
		m_activeQueryPool->queryMap.emplace(key, TimestampPair{ queryNum, queryNum });
	}
}

void GPUProfiler::endProfile(CommandBuffer& cmd, VkPipelineStageFlagBits2 stage, float* key)
{
	if (m_activeQueryPool && m_activeQueryPool->queryMap.find(key) != m_activeQueryPool->queryMap.end()) {
		uint32_t queryNum = m_activeQueryPool->queryPool.writeTimestamp(cmd, stage);
		m_activeQueryPool->queryMap[key].endTimestamp = queryNum;
	}
}

void GPUProfiler::getResults(uint32_t frameID)
{
	std::vector<uint64_t> results;
	if (m_queryPoolStorage[frameID].queryPool.getResults(results) == VK_SUCCESS) {
		for (auto& query : m_queryPoolStorage[frameID].queryMap) {
			float duration = m_timeStampPeriod * (results[query.second.endTimestamp] - results[query.second.beginTimestamp]) / 1000000.f;
			*query.first = duration;
		}

		m_queryPoolStorage[frameID].queryMap.clear();
		m_queryPoolStorage[frameID].queryPool.resetPool();
	}
}
