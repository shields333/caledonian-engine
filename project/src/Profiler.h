#pragma once

#include <vector>
#include <unordered_map>

#include "VK/QueryPool.h"

class CommandBuffer;

class GPUProfiler {
public:
	GPUProfiler(uint32_t poolCount, float timeStampPeriod);
	~GPUProfiler();

	void beginSession(uint32_t frameID);
	void endSession();

	void beginProfile(CommandBuffer& cmd, VkPipelineStageFlagBits2 stage, float* key);
	void endProfile(CommandBuffer& cmd, VkPipelineStageFlagBits2 stage, float* key);

	void getResults(uint32_t frameID);

private:
	struct TimestampPair {
		uint32_t beginTimestamp;
		uint32_t endTimestamp;
	};

	struct QueryPoolPair {
		QueryPoolPair(uint32_t c, VkQueryType t) : queryPool(c, t) {}

		QueryPool queryPool;
		std::unordered_map<float*, TimestampPair> queryMap;
	};

	std::vector<QueryPoolPair> m_queryPoolStorage;

	float m_timeStampPeriod;

	QueryPoolPair* m_activeQueryPool = nullptr;
};