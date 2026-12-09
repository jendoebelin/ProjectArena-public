// OpenXR projection views. Each render target owns its depth, multisample and fade buffers.
// Stereo is the default. A Quest runtime can also advertise outer L/R followed by inset L/R.
static bool quadViewsActive(const App& a) {
    return a.viewType != XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
}

#ifdef __ANDROID__
static bool headsetOffersQuadViews(XrInstance instance, XrSystemId system) {
    uint32_t count = 0;
    if (XR_FAILED(xrEnumerateViewConfigurations(instance, system, 0, &count, nullptr)) || !count) return false;
    std::vector<XrViewConfigurationType> configs(count);
    if (XR_FAILED(xrEnumerateViewConfigurations(instance, system, count, &count, configs.data()))) return false;
    return std::find(configs.begin(), configs.end(), XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO_WITH_FOVEATED_INSET) != configs.end();
}
#endif

static void destroyViewSwapchains(App& a) {
    for (auto& s : a.swaps) {
        if (s.capFbo) glDeleteFramebuffers(1, &s.capFbo);
        if (s.capTex) glDeleteTextures(1, &s.capTex);
        if (s.ms.fbo) glDeleteFramebuffers(1, &s.ms.fbo);
        if (s.ms.col) glDeleteRenderbuffers(1, &s.ms.col);
        if (s.ms.depth) glDeleteRenderbuffers(1, &s.ms.depth);
        if (s.fbo) glDeleteFramebuffers(1, &s.fbo);
        if (s.depth) glDeleteRenderbuffers(1, &s.depth);
        if (s.handle) xrDestroySwapchain(s.handle);
        s = Swap{};
    }
    a.views.clear();
    a.viewType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
}

static bool createViewSwapchains(App& a, XrViewConfigurationType type) {
    const bool stereo = type == XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
    const uint32_t expected = stereo ? 2 : 4;
    uint32_t count = 0;
    XR_CHECK(xrEnumerateViewConfigurationViews(a.instance, a.system, type, 0, &count, nullptr));
    if (count != expected) { LOGE("view configuration %d: expected %u views, got %u", (int)type, expected, count); return false; }
    std::vector<XrViewConfigurationView> cfg(count, {XR_TYPE_VIEW_CONFIGURATION_VIEW});
    XR_CHECK(xrEnumerateViewConfigurationViews(a.instance, a.system, type, count, &count, cfg.data()));
    if (count != expected) return false;

    uint32_t nf = 0;
    XR_CHECK(xrEnumerateSwapchainFormats(a.session, 0, &nf, nullptr));
    if (!nf) return false;
    std::vector<int64_t> formats(nf);
    XR_CHECK(xrEnumerateSwapchainFormats(a.session, nf, &nf, formats.data()));
    if (!nf) return false;
    int64_t fmt = formats.front();
    for (auto f : formats) if (f == GL_SRGB8_ALPHA8) fmt = f;

    for (uint32_t i = 0; i < count; ++i) {
        Swap& s = a.swaps[i];
        const auto& v = cfg[i];
        if (!v.recommendedImageRectWidth || v.recommendedImageRectWidth > INT32_MAX ||
            !v.recommendedImageRectHeight || v.recommendedImageRectHeight > INT32_MAX) return false;
        s.w = (int32_t)v.recommendedImageRectWidth;
        s.h = (int32_t)v.recommendedImageRectHeight;
        XrSwapchainCreateInfo ci{XR_TYPE_SWAPCHAIN_CREATE_INFO};
        ci.usageFlags = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT | XR_SWAPCHAIN_USAGE_SAMPLED_BIT;
        ci.format = fmt;
        ci.sampleCount = 1;
        ci.width = s.w;
        ci.height = s.h;
        ci.faceCount = 1;
        ci.arraySize = 1;  // the existing GLES renderer draws each view to a separate 2D target
        ci.mipCount = 1;
        XrSwapchainCreateInfoFoveationFB fov{XR_TYPE_SWAPCHAIN_CREATE_INFO_FOVEATION_FB};
        if (stereo && a.hasFoveation) ci.next = &fov;
        XrResult made = xrCreateSwapchain(a.session, &ci, &s.handle);
        if (XR_FAILED(made) && ci.next) {
            LOGW("foveation: the swapchain refused it (%d); made without", (int)made);
            a.hasFoveation = false;
            ci.next = nullptr;
            made = xrCreateSwapchain(a.session, &ci, &s.handle);
        }
        XR_CHECK(made);
        uint32_t ni = 0;
        XR_CHECK(xrEnumerateSwapchainImages(s.handle, 0, &ni, nullptr));
        if (!ni) return false;
        s.images.assign(ni, {kSwapImageType});
        XR_CHECK(xrEnumerateSwapchainImages(s.handle, ni, &ni, (XrSwapchainImageBaseHeader*)s.images.data()));
        if (ni != s.images.size()) return false;
        glGenRenderbuffers(1, &s.depth);
        glBindRenderbuffer(GL_RENDERBUFFER, s.depth);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, s.w, s.h);
#ifdef __ANDROID__
        GLint allocatedWidth = 0;
        glGetRenderbufferParameteriv(GL_RENDERBUFFER, GL_RENDERBUFFER_WIDTH, &allocatedWidth);
        if (allocatedWidth != s.w) { LOGE("view %u depth buffer allocation failed", i); return false; }
#endif
        glGenFramebuffers(1, &s.fbo);
        if (!s.depth || !s.fbo) return false;
        s.ms.fmt = (GLenum)fmt;
        LOGI("%s view %u swapchain %dx%d fmt 0x%llx images %u", stereo ? "stereo" : i < 2 ? "outer" : "inset",
             i, s.w, s.h, (long long)fmt, ni);
    }
    a.views.assign(count, {XR_TYPE_VIEW});
    a.viewType = type;
    a.foveationSet = -1;
    return true;
}

static bool beginViewSession(App& a) {
    XrSessionBeginInfo bi{XR_TYPE_SESSION_BEGIN_INFO};
#ifdef __ANDROID__
    // Settings are loaded before the first READY. Keep the chosen configuration across sleep/resume.
    if (quadViewsActive(a) || (a.views.empty() && a.quadViewsRequested && a.quadViewsAvailable)) {
        bi.primaryViewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO_WITH_FOVEATED_INSET;
        if (quadViewsActive(a) || createViewSwapchains(a, bi.primaryViewConfigurationType)) {
            const XrResult r = xrBeginSession(a.session, &bi);
            if (XR_SUCCEEDED(r)) { LOGI("view mode: quad views (4)"); return true; }
            LOGW("quad views: xrBeginSession refused the mode (%d)", (int)r);
        }
        LOGW("quad views could not start; using stereo for this launch");
        destroyViewSwapchains(a);
        a.quadViewsAvailable = false;
    }
#endif
    bi.primaryViewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
    if (a.views.empty() && !createViewSwapchains(a, bi.primaryViewConfigurationType)) {
        destroyViewSwapchains(a);
        return false;
    }
    XR_CHECK(xrBeginSession(a.session, &bi));
    LOGI("view mode: stereo (2)");
    return true;
}

static bool locateProjectionViews(App& a, XrTime predicted) {
    XrViewLocateInfo vl{XR_TYPE_VIEW_LOCATE_INFO};
    vl.viewConfigurationType = a.viewType;
    vl.displayTime = predicted;
    vl.space = a.appSpace;
    XrViewState vs{XR_TYPE_VIEW_STATE};
    uint32_t count = 0;
    XR_CHECK(xrLocateViews(a.session, &vl, &vs, (uint32_t)a.views.size(), &count, a.views.data()));
    constexpr XrViewStateFlags valid = XR_VIEW_STATE_POSITION_VALID_BIT | XR_VIEW_STATE_ORIENTATION_VALID_BIT;
    return count == a.views.size() && (vs.viewStateFlags & valid) == valid;
}
