<script setup lang="ts">
import { computed, ref } from 'vue'
import {
  COLOR_TEMP_ITEMS,
  GAMUT_ITEMS,
  HDR_TONE_ITEMS,
  LOCAL_DIMMING_ITEMS,
  MEMC_ITEMS,
  RESPONSE_TIME_ITEMS,
  primaryPictureMode,
} from '../types/monitor.ts'
import {
  capabilities,
  isHdr,
  monitor,
  online,
  resetPictureMode,
  setColorGains,
  setParam,
  setPictureModeKind,
} from '../stores/monitorStore.ts'

const showFineTune = ref(false)
const currentModeKind = computed(() => primaryPictureMode(monitor.pictureMode))

function onRgbInput(channel: 'r' | 'g' | 'b', event: Event) {
  const input = event.target as HTMLInputElement
  const raw = Number.parseInt(input.value.trim(), 10)
  const fallback = channel === 'r' ? monitor.redGain : channel === 'g' ? monitor.greenGain : monitor.blueGain
  const clamped = Number.isNaN(raw) ? fallback : Math.min(1524, Math.max(524, raw))
  input.value = String(clamped)
  const r = channel === 'r' ? clamped : monitor.redGain
  const g = channel === 'g' ? clamped : monitor.greenGain
  const b = channel === 'b' ? clamped : monitor.blueGain
  setColorGains(r, g, b)
}
</script>

<template>
  <div class="max-w-2xl mx-auto">
    <section class="rounded-2xl bg-[#2B2B2E] border border-white/[0.08] p-4 space-y-4">
      <div class="flex items-center justify-between gap-2">
        <h2 class="text-base font-semibold text-[#F2F2F2]">画质调节</h2>
        <span class="text-xs px-2.5 py-0.5 rounded-full bg-[#353539] text-[#A8A8AE] tabular-nums">
          {{ isHdr ? 'HDR 槽位' : 'SDR 槽位' }} · #{{ monitor.pictureMode }}
        </span>
      </div>

      <!-- Picture Mode -->
      <div class="space-y-1.5">
        <span class="text-[13px] text-[#A8A8AE]">画面模式</span>
        <div class="grid grid-cols-3 gap-2">
          <button
            v-for="m in ([['standard', '标准'], ['game', '游戏'], ['movie', '电影']] as const)"
            :key="m[0]"
            type="button"
            :disabled="!online"
            :class="[
              'min-h-[44px] rounded-xl text-[15px] font-medium border transition cursor-pointer disabled:opacity-50',
              currentModeKind === m[0]
                ? 'bg-[#4CC2FF] border-[#4CC2FF] text-[#0B1924] font-semibold'
                : 'bg-[#353539] border-white/[0.07] text-[#F2F2F2] hover:bg-[#3E3E43]',
            ]"
            @click="setPictureModeKind(m[0])"
          >
            {{ m[1] }}
          </button>
        </div>
      </div>

      <!-- Local Dimming -->
      <div class="space-y-1.5">
        <span class="text-[13px] text-[#A8A8AE]">精密控光</span>
        <div class="grid grid-cols-4 gap-2">
          <button
            v-for="item in LOCAL_DIMMING_ITEMS"
            :key="item.value"
            type="button"
            :disabled="!online"
            :class="[
              'min-h-[44px] rounded-xl text-[15px] border transition cursor-pointer disabled:opacity-50',
              monitor.localDimming === item.value
                ? 'bg-[#4CC2FF] border-[#4CC2FF] text-[#0B1924] font-semibold'
                : 'bg-[#353539] border-white/[0.07] text-[#F2F2F2] hover:bg-[#3E3E43]',
            ]"
            @click="setParam('local_dimming', item.value)"
          >
            {{ item.label }}
          </button>
        </div>
      </div>

      <!-- Color Temp -->
      <div class="space-y-2">
        <span class="text-[13px] text-[#A8A8AE]">色温</span>
        <div class="grid grid-cols-5 gap-1.5">
          <button
            v-for="item in COLOR_TEMP_ITEMS"
            :key="item.value"
            type="button"
            :disabled="!online"
            :class="[
              'min-h-[44px] rounded-xl text-[13px] sm:text-sm whitespace-nowrap border transition cursor-pointer disabled:opacity-50',
              monitor.colorTemp === item.value
                ? 'bg-[#4CC2FF] border-[#4CC2FF] text-[#0B1924] font-semibold'
                : 'bg-[#353539] border-white/[0.07] text-[#F2F2F2] hover:bg-[#3E3E43]',
            ]"
            @click="item.value === 3 ? setColorGains(monitor.redGain, monitor.greenGain, monitor.blueGain) : setParam('color_temp', item.value)"
          >
            {{ item.label }}
          </button>
        </div>

        <div v-if="monitor.colorTemp === 3" class="rounded-xl bg-[#232326] border border-white/[0.08] p-3.5 space-y-3">
          <div class="space-y-1.5">
            <div class="flex items-center justify-between text-[13px]">
              <span class="text-[#FF99A4]">红增益 (R)</span>
              <input
                type="number"
                inputmode="numeric"
                min="524"
                max="1524"
                :value="monitor.redGain"
                :disabled="!online"
                class="w-[68px] px-2 py-0.5 text-right text-[13px] tabular-nums font-medium text-[#F2F2F2] bg-[#2D2D31] border border-white/[0.12] rounded-lg focus:outline-none focus:border-[#4CC2FF] disabled:opacity-50"
                @change="onRgbInput('r', $event)"
                @keydown.enter="($event.target as HTMLInputElement).blur()"
              />
            </div>
            <input type="range" min="524" max="1524" :value="monitor.redGain" :disabled="!online" class="gpro-slider" @input="setColorGains(Number(($event.target as HTMLInputElement).value), monitor.greenGain, monitor.blueGain)" />
          </div>
          <div class="space-y-1.5">
            <div class="flex items-center justify-between text-[13px]">
              <span class="text-[#6CCB5F]">绿增益 (G)</span>
              <input
                type="number"
                inputmode="numeric"
                min="524"
                max="1524"
                :value="monitor.greenGain"
                :disabled="!online"
                class="w-[68px] px-2 py-0.5 text-right text-[13px] tabular-nums font-medium text-[#F2F2F2] bg-[#2D2D31] border border-white/[0.12] rounded-lg focus:outline-none focus:border-[#4CC2FF] disabled:opacity-50"
                @change="onRgbInput('g', $event)"
                @keydown.enter="($event.target as HTMLInputElement).blur()"
              />
            </div>
            <input type="range" min="524" max="1524" :value="monitor.greenGain" :disabled="!online" class="gpro-slider" @input="setColorGains(monitor.redGain, Number(($event.target as HTMLInputElement).value), monitor.blueGain)" />
          </div>
          <div class="space-y-1.5">
            <div class="flex items-center justify-between text-[13px]">
              <span class="text-[#4CC2FF]">蓝增益 (B)</span>
              <input
                type="number"
                inputmode="numeric"
                min="524"
                max="1524"
                :value="monitor.blueGain"
                :disabled="!online"
                class="w-[68px] px-2 py-0.5 text-right text-[13px] tabular-nums font-medium text-[#F2F2F2] bg-[#2D2D31] border border-white/[0.12] rounded-lg focus:outline-none focus:border-[#4CC2FF] disabled:opacity-50"
                @change="onRgbInput('b', $event)"
                @keydown.enter="($event.target as HTMLInputElement).blur()"
              />
            </div>
            <input type="range" min="524" max="1524" :value="monitor.blueGain" :disabled="!online" class="gpro-slider" @input="setColorGains(monitor.redGain, monitor.greenGain, Number(($event.target as HTMLInputElement).value))" />
          </div>
        </div>
      </div>

      <!-- Response Time -->
      <div class="space-y-1.5">
        <span class="text-[13px] text-[#A8A8AE]">灰阶响应时间</span>
        <div class="grid grid-cols-3 gap-2">
          <button
            v-for="item in RESPONSE_TIME_ITEMS"
            :key="item.value"
            type="button"
            :disabled="!online"
            :class="[
              'min-h-[44px] rounded-xl text-[15px] border transition cursor-pointer disabled:opacity-50',
              monitor.responseTime === item.value
                ? 'bg-[#4CC2FF] border-[#4CC2FF] text-[#0B1924] font-semibold'
                : 'bg-[#353539] border-white/[0.07] text-[#F2F2F2] hover:bg-[#3E3E43]',
            ]"
            @click="setParam('response_time', item.value)"
          >
            {{ item.label }}
          </button>
        </div>
      </div>

      <!-- HDR Tone Mapping -->
      <div v-if="isHdr" class="space-y-1.5">
        <span class="text-[13px] text-amber-300">HDR 色调映射</span>
        <div class="grid grid-cols-4 gap-2">
          <button
            v-for="item in HDR_TONE_ITEMS"
            :key="item.value"
            type="button"
            :disabled="!online"
            :class="[
              'min-h-[44px] rounded-xl text-[15px] border transition cursor-pointer disabled:opacity-50',
              monitor.hdrToneMapping === item.value
                ? 'bg-amber-400 border-amber-400 text-[#1C1C1E] font-semibold'
                : 'bg-[#353539] border-white/[0.07] text-[#F2F2F2] hover:bg-[#3E3E43]',
            ]"
            @click="setParam('hdr_tone_mapping', item.value)"
          >
            {{ item.label }}
          </button>
        </div>
      </div>

      <!-- Gamut & MEMC selects -->
      <div class="grid grid-cols-2 gap-3">
        <label class="space-y-1.5 block">
          <span class="text-[13px] text-[#A8A8AE]">色域</span>
          <select
            :value="monitor.gamut"
            :disabled="!online"
            class="w-full h-11 px-3 rounded-xl bg-[#353539] border border-white/[0.08] text-[#F2F2F2] text-[15px] focus:border-[#4CC2FF]"
            @change="setParam('gamut', Number(($event.target as HTMLSelectElement).value))"
          >
            <option v-for="item in GAMUT_ITEMS" :key="item.value" :value="item.value">{{ item.label }}</option>
          </select>
        </label>
        <label class="space-y-1.5 block">
          <span class="text-[13px] text-[#A8A8AE]">运动补偿 (MEMC)</span>
          <select
            :value="monitor.memc"
            :disabled="!online"
            class="w-full h-11 px-3 rounded-xl bg-[#353539] border border-white/[0.08] text-[#F2F2F2] text-[15px] focus:border-[#4CC2FF]"
            @change="setParam('memc', Number(($event.target as HTMLSelectElement).value))"
          >
            <option v-for="item in MEMC_ITEMS" :key="item.value" :value="item.value">{{ item.label }}</option>
          </select>
        </label>
      </div>

      <!-- Switches -->
      <div class="divide-y divide-white/[0.08] rounded-xl bg-[#232326] border border-white/[0.06] px-3.5">
        <div class="flex items-center justify-between py-3">
          <span class="text-[15px] text-[#F2F2F2]">自动光感</span>
          <button
            type="button"
            :disabled="!online"
            :class="[
              'w-12 h-7 rounded-full p-0.5 transition cursor-pointer',
              monitor.lightSensor ? 'bg-[#4CC2FF]' : 'bg-[#45454A]',
            ]"
            @click="setParam('light_sensor', monitor.lightSensor ? 0 : 1)"
          >
            <span :class="['block w-6 h-6 rounded-full transition-transform', monitor.lightSensor ? 'translate-x-5 bg-[#0B1924]' : 'translate-x-0 bg-[#F2F2F2]']" />
          </button>
        </div>
        <div v-if="capabilities.hasDynamicDefinition" class="flex items-center justify-between py-3">
          <span class="text-[15px] text-[#F2F2F2]">动态清晰度</span>
          <button
            type="button"
            :disabled="!online"
            :class="[
              'w-12 h-7 rounded-full p-0.5 transition cursor-pointer',
              monitor.dynamicDefinition ? 'bg-[#4CC2FF]' : 'bg-[#45454A]',
            ]"
            @click="setParam('dynamic_definition', monitor.dynamicDefinition ? 0 : 1)"
          >
            <span :class="['block w-6 h-6 rounded-full transition-transform', monitor.dynamicDefinition ? 'translate-x-5 bg-[#0B1924]' : 'translate-x-0 bg-[#F2F2F2]']" />
          </button>
        </div>
      </div>

      <!-- Collapsible fine-tune sliders -->
      <div class="space-y-3">
        <button
          type="button"
          class="w-full flex items-center justify-between gap-3 px-3.5 py-3 rounded-xl bg-[#353539] border border-white/[0.08] hover:bg-[#3E3E43] text-[14px] text-[#F2F2F2] cursor-pointer transition"
          @click="showFineTune = !showFineTune"
        >
          <span class="text-left leading-snug">画面微调（黑电平 / 对比度 / 饱和度 / 色调 / 锐度）</span>
          <span class="shrink-0 whitespace-nowrap text-[13px] text-[#4CC2FF] font-medium">{{ showFineTune ? '收起' : '展开' }}</span>
        </button>

        <div v-if="showFineTune" class="rounded-xl bg-[#232326] border border-white/[0.08] p-3.5 space-y-3.5">
          <div
            v-for="s in ([
              ['black_level', '黑色级别', monitor.blackLevel],
              ['contrast', '对比度', monitor.contrast],
              ['saturation', '饱和度', monitor.saturation],
              ['hue', '色调', monitor.hue],
              ['sharpness', '锐度', monitor.sharpness],
            ] as const)"
            :key="s[0]"
            class="space-y-1.5"
          >
            <div class="flex justify-between text-[13px]">
              <span class="text-[#A8A8AE]">{{ s[1] }}</span>
              <span class="tabular-nums text-[#4CC2FF] font-medium">{{ s[2] }}</span>
            </div>
            <input
              type="range"
              min="0"
              max="100"
              :value="s[2]"
              class="gpro-slider"
              @input="setParam(s[0], Number(($event.target as HTMLInputElement).value), true)"
            />
          </div>
        </div>
      </div>

      <button
        type="button"
        :disabled="!online"
        class="w-full h-11 rounded-xl bg-[#353539] border border-white/[0.08] hover:bg-[#3E3E43] text-[14px] font-medium text-[#A8A8AE] hover:text-[#F2F2F2] cursor-pointer disabled:opacity-50 transition"
        @click="resetPictureMode"
      >
        恢复当前画面模式默认
      </button>
    </section>
  </div>
</template>
