// 自己相関から基本周期を選ぶ処理（estimatebasefreq の後半）。
// macOS 版 (czt.cpp) と Windows 版 (noveclib/czt.cpp) で共用する。

#ifndef BASEFREQPICK_H
#define BASEFREQPICK_H

#include <math.h>
#include <vector>

// acf: 長さ length の区間の循環自己相関（acf[0] がラグ 0。スケールは問わない）。
// 戻り値: 区間内に含まれる周期の数（区間長 / 基本周期）。求められないときは 0。
// ループ区間は循環して鳴るので、区間内に周期性が無ければ区間全体で 1 周期とみなして 1 を返す。
template <typename T>
int PickBaseCyclesFromACF(const T* acf, int length)
{
	if (length < 4 || !(acf[0] > 0)) return 0;

	const int maxLag = length / 2;
	const double norm = 1.0 / acf[0];
	// 整数ラグの自己相関（対称なので length/2 を超えるラグは折り返して読む）
	auto r = [&](int lag) -> double {
		lag %= length;
		if (lag < 0) lag += length;
		if (lag > maxLag) lag = length - lag;
		return acf[lag] * norm;
	};
	// 半分のラグの値を引いて、1 オクターブ下の周期を誤検出しにくくする
	auto enhanced = [&](int lag) -> double {
		double a = r(lag);
		double h = (lag % 2) ? (r(lag / 2) + r(lag / 2 + 1)) * 0.5 : r(lag / 2);
		if (a < 0) a = 0;
		if (h < 0) h = 0;
		return a - h;
	};

	// 小数ラグの自己相関を整数ラグの値から窓付き sinc 補間で求める
	// （1/3 乗で圧縮したスペクトルの自己相関は山が鋭く、周期が整数サンプルでないと
	//   整数ラグの値だけでは山の高さを低く見積もってしまう）
	auto rExact = [&](double lag) -> double {
		const int kTaps = 24;
		const double pi = 3.14159265358979323846;
		const int center = (int)floor(lag);
		const double frac = lag - center;
		if (frac == 0) return r(center);
		double sum = 0;
		for (int j = -kTaps + 1; j <= kTaps; j++) {
			const double x = frac - j;
			const double sinc = sin(pi * x) / (pi * x);
			const double win = 0.5 + 0.5 * cos(pi * x / kTaps);
			sum += r(center + j) * sinc * win;
		}
		return sum;
	};
	// 整数ラグ index 付近で自己相関が最大になる小数ラグを求め、その強調値を返す
	auto refine = [&](int index, double* outLag) -> double {
		double lo = index - 1.0, hi = index + 1.0;
		if (lo < 0.5) lo = 0.5;
		const double g = 0.61803398874989484820;
		double x1 = hi - g * (hi - lo), x2 = lo + g * (hi - lo);
		double f1 = rExact(x1), f2 = rExact(x2);
		for (int it = 0; it < 24; it++) {
			if (f1 < f2) { lo = x1; x1 = x2; f1 = f2; x2 = lo + g * (hi - lo); f2 = rExact(x2); }
			else         { hi = x2; x2 = x1; f2 = f1; x1 = hi - g * (hi - lo); f1 = rExact(x1); }
		}
		const double lag = (lo + hi) * 0.5;
		double a = rExact(lag), h = rExact(lag * 0.5);
		if (a < 0) a = 0;
		if (h < 0) h = 0;
		*outLag = lag;
		return a - h;
	};

	// 整数ラグで候補の山を探す
	double coarseBest = 0;
	for (int i = 1; i <= maxLag; i++) {
		const double e = enhanced(i);
		if (e > coarseBest) coarseBest = e;
	}

	// 候補の山を精密化する
	const double kCandidate = 0.3;
	std::vector<double> candLag, candVal;
	double best = 0;
	for (int i = 1; i <= maxLag; i++) {
		const double e = enhanced(i);
		if (e <= 0 || e < coarseBest * kCandidate || e < enhanced(i - 1) || e < enhanced(i + 1)) continue;
		double lag;
		const double v = refine(i, &lag);
		candLag.push_back(lag);
		candVal.push_back(v);
		if (v > best) best = v;
	}
	// 区間内に有意な周期性が見つからない: 区間全体で 1 周期
	// （短い区間ほど偶然の相関が大きいので閾値を上げる）
	double threshold = 2.0 / sqrt((double)length);
	if (threshold < 0.02) threshold = 0.02;
	if (best < threshold) return 1;

	// ほぼ同じ高さの山が並ぶときは最も短いラグを採る
	size_t bestIdx = 0;
	for (size_t c = 0; c < candLag.size(); c++) {
		if (candVal[c] >= best * 0.97) { bestIdx = c; break; }
	}
	best = candVal[bestIdx];
	double lag = candLag[bestIdx];
	// 最良のラグの 1/k の位置にも十分な山があれば、そちらが基本周期
	// （最良のラグは基本周期の整数倍になっていることがある）
	for (int k = 8; k >= 2; k--) {
		const double target = candLag[bestIdx] / k;
		if (target < 1.0) continue;
		bool found = false;
		for (size_t c = 0; c < bestIdx; c++) {
			if (fabs(candLag[c] - target) <= 0.5 + target * 0.02 && candVal[c] >= best * 0.55) {
				lag = candLag[c];
				found = true;
				break;
			}
		}
		if (found) break;
	}

	int cycles = (int)floor(length / lag + 0.5);
	if (cycles < 1) cycles = 1;
	return cycles;
}

#endif // BASEFREQPICK_H
