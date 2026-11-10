/* Scatterlist helpers (lib/scatterlist.c subset). SPDX-License-Identifier: GPL-2.0-only */
#include <linux/kernel.h>
#include <linux/scatterlist.h>
#include <linux/slab.h>
#include <linux/mm.h>

void sg_init_table(struct scatterlist *sgl, unsigned int nents)
{
	memset(sgl, 0, sizeof(*sgl) * nents);
	if (nents)
		sg_mark_end(&sgl[nents - 1]);
}

void sg_set_buf(struct scatterlist *sg, const void *buf, unsigned int buflen)
{
	sg->page_link &= SG_PAGE_LINK_MASK;
	sg->lkpi_virt = (void *)buf;
	sg->offset = 0;
	sg->length = buflen;
}

void sg_init_one(struct scatterlist *sg, const void *buf, unsigned int buflen)
{
	sg_init_table(sg, 1);
	sg_set_buf(sg, buf, buflen);
}

int sg_nents(struct scatterlist *sg)
{
	int nents;

	for (nents = 0; sg; sg = sg_next(sg))
		nents++;
	return nents;
}

int sg_alloc_table(struct sg_table *table, unsigned int nents, gfp_t gfp_mask)
{
	table->sgl = kmalloc_array(nents, sizeof(struct scatterlist), gfp_mask);
	if (!table->sgl)
		return -12;
	sg_init_table(table->sgl, nents);
	table->nents = table->orig_nents = nents;
	return 0;
}

void sg_free_table(struct sg_table *table)
{
	kfree(table->sgl);
	table->sgl = NULL;
	table->nents = table->orig_nents = 0;
}

static size_t lkpi_sg_copy(struct scatterlist *sgl, unsigned int nents, void *buf,
			   size_t buflen, off_t skip, bool to_buffer)
{
	struct scatterlist *sg;
	size_t done = 0;
	unsigned int i;

	for_each_sg(sgl, sg, nents, i) {
		size_t len = sg->length;
		u8 *p = sg_virt(sg);

		if (skip >= (off_t)len) {
			skip -= len;
			continue;
		}
		p += skip;
		len -= skip;
		skip = 0;
		len = min(len, buflen - done);
		if (to_buffer)
			memcpy((u8 *)buf + done, p, len);
		else
			memcpy(p, (const u8 *)buf + done, len);
		done += len;
		if (done == buflen)
			break;
	}
	return done;
}

size_t sg_copy_from_buffer(struct scatterlist *sgl, unsigned int nents, const void *buf, size_t buflen)
{
	return lkpi_sg_copy(sgl, nents, (void *)buf, buflen, 0, false);
}

size_t sg_copy_to_buffer(struct scatterlist *sgl, unsigned int nents, void *buf, size_t buflen)
{
	return lkpi_sg_copy(sgl, nents, buf, buflen, 0, true);
}

size_t sg_pcopy_from_buffer(struct scatterlist *sgl, unsigned int nents, const void *buf,
			    size_t buflen, off_t skip)
{
	return lkpi_sg_copy(sgl, nents, (void *)buf, buflen, skip, false);
}

size_t sg_pcopy_to_buffer(struct scatterlist *sgl, unsigned int nents, void *buf,
			  size_t buflen, off_t skip)
{
	return lkpi_sg_copy(sgl, nents, buf, buflen, skip, true);
}

struct scatterlist *sgl_alloc(unsigned long long length, gfp_t gfp, unsigned int *nent_p)
{
	unsigned int nent = DIV_ROUND_UP(length, PAGE_SIZE), i;
	struct scatterlist *sgl, *sg;

	sgl = kmalloc_array(nent, sizeof(*sgl), gfp);
	if (!sgl)
		return NULL;
	sg_init_table(sgl, nent);
	for_each_sg(sgl, sg, nent, i) {
		struct page *page = alloc_page(gfp);
		unsigned int elem = min_t(unsigned long long, PAGE_SIZE, length);

		if (!page) {
			sg_mark_end(sg);
			sgl_free(sgl);
			return NULL;
		}
		sg_set_page(sg, page, elem, 0);
		length -= elem;
	}
	if (nent_p)
		*nent_p = nent;
	return sgl;
}

void sgl_free(struct scatterlist *sgl)
{
	struct scatterlist *sg;

	for (sg = sgl; sg; sg = sg_next(sg))
		if (sg_page(sg))
			__free_page(sg_page(sg));
	kfree(sgl);
}
